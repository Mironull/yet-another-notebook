#include <gtest/gtest.h>

#include "blocknote/MainWindow.hpp"
#include "blocknote/PluginPackage.hpp"
#include "blocknote/SampleNotes.hpp"
namespace blocknote {
namespace {
void setup(const QTemporaryDir& dir) {
  auto folder = dir.filePath("plugins/Search.yanplugin");
  ASSERT_TRUE(QDir().mkpath(folder));
  QFile manifest(folder + "/manifest.json");
  ASSERT_TRUE(manifest.open(QIODevice::WriteOnly));
  manifest.write(R"({
  "id": "org.blocknote.semantic",
  "name": "Поиск по смыслу",
  "type": "python",
  "entrypoint": "main.py",
  "author": "mironull",
  "description": "Локальные модели E5 и Qwen · Индекс SQLite",
  "version": "2.0.0",
  "apiVersion": 1,
  "capabilities": ["search"],
  "platforms": ["macos-arm64"]
}
)");
  manifest.close();
  QFile entry(folder + "/main.py");
  ASSERT_TRUE(entry.open(QIODevice::WriteOnly));
  entry.write(R"(import json,sys,time
for line in sys.stdin:
 r=json.loads(line)
 p=r['params']
 if r['method']=='slow': time.sleep(5)
 if r['method']=='bad': r['id']+=1
 scores=[0.95 if 'Умные указатели' in p['blocks'][i] else 0.5 for i in p.get('ids',[])]
 print(json.dumps(dict(jsonrpc='2.0',id=r['id'],result=dict(scores=scores))),flush=True)
)");
}
void environment(PluginManager& manager) {
  auto venv = manager.dataDir("org.blocknote.semantic") + "/venv";
  ASSERT_TRUE(QDir().mkpath(venv + "/bin"));
  QFile wrapper(venv + "/bin/python");
  ASSERT_TRUE(wrapper.open(QIODevice::WriteOnly));
  wrapper.write("#!/bin/sh\nexec /usr/bin/python3 \"$@\"\n");
  wrapper.close();
  ASSERT_TRUE(wrapper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
  ASSERT_TRUE(QFile(venv + "/.ready").open(QIODevice::WriteOnly));
}
const QString kId = "org.blocknote.semantic";
}  // namespace
TEST(Semantic, Percent) {
  EXPECT_EQ(similarityPercent(0.809f), QStringLiteral("80,9\u00a0%"));
  EXPECT_EQ(similarityPercent(0), QStringLiteral("0,0\u00a0%"));
  EXPECT_EQ(similarityPercent(-0.25f), QStringLiteral("-25,0\u00a0%"));
  EXPECT_EQ(similarityPercent(1.00001f), QStringLiteral("100,0\u00a0%"));
}
TEST(Semantic, InvalidManifest) {
  QTemporaryDir dir;
  setup(dir);
  auto package = dir.filePath("plugins/Search.yanplugin");
  QFile file(package + "/manifest.json");
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  auto original = file.readAll();
  file.close();
  for (auto invalid :
       {QByteArray("{"), QByteArray(original).replace("macos-arm64", "other"),
        QByteArray(original).replace("main.py", "../main.py"),
        QByteArray(original).replace(": 1,", ": 4,")}) {
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(invalid);
    file.close();
    EXPECT_FALSE(PluginPackage::inspect(package).error.isEmpty());
  }
}
TEST(Semantic, Package) {
  QTemporaryDir dir;
  setup(dir);
  auto source = dir.filePath("plugins/Search.yanplugin");
  auto dest = dir.filePath("installed");
  EXPECT_TRUE(PluginPackage::install(source, dest).isEmpty());
  EXPECT_FALSE(PluginPackage::install(source, dest).isEmpty());
  EXPECT_FALSE(PluginPackage::remove(source, dest).isEmpty());
  PluginManager manager(dir.filePath("plugins.ini"));
  manager.scan(dest);
  EXPECT_FALSE(manager.enable(kId));
  environment(manager);
  ASSERT_TRUE(manager.enable(kId));
  auto* adapter = manager.adapter(kId);
  EXPECT_TRUE(adapter->request("bad").contains("error"));
  EXPECT_TRUE(adapter->request("slow", {}, 100).contains("error"));
  EXPECT_FALSE(adapter->request("status").contains("error"));
  EXPECT_TRUE(manager.disable(kId));
  EXPECT_FALSE(manager.searchProvider());
  ASSERT_TRUE(manager.enable(kId));
  EXPECT_TRUE(manager.uninstall(manager.installed().first(), dest).isEmpty());
  EXPECT_TRUE(QFileInfo::exists(manager.dataDir(kId) + "/venv/.ready"));
  ASSERT_TRUE(QFile::link(source + "/main.py", source + "/link"));
  EXPECT_FALSE(PluginPackage::install(source, dest).isEmpty());
}
TEST(Semantic, RussianRanking) {
  auto root = qEnvironmentVariable("YAN_SEARCH_BUILD");
  if (root.isEmpty()) GTEST_SKIP() << "YAN_SEARCH_BUILD";
  QTemporaryDir dir;
  auto dest = dir.filePath("plugins");
  auto error = PluginPackage::install(root + "/SemanticSearch.yanplugin", dest);
  ASSERT_TRUE(error.isEmpty()) << error.toStdString();
  PluginManager manager(dir.filePath("plugins.ini"));
  manager.scan(dest);
  auto data = manager.dataDir(kId);
  QDir().mkpath(data);
  ASSERT_TRUE(QFile::link(root + "/venv", data + "/venv"));
  ASSERT_TRUE(manager.enable(kId));
  auto* adapter = manager.adapter(kId);
  for (auto model : QStringList{"e5", "qwen"}) {
    auto path = root + "/models/" + (model == "e5" ? "e5" : "qwen.gguf");
    auto result = adapter->request("selectModel",
                                   {{"model", model}, {"path", path}}, 120000);
    ASSERT_FALSE(result.contains("error"))
        << result["error"].toString().toStdString();
    QJsonObject blocks{{"1", "Билеты на поезд и бронирование гостиницы"},
                       {"2", "Пробежка в парке и утренняя гимнастика"}};
    auto rank =
        adapter->indexedRank("где переночевать в поездке", blocks, {"1", "2"});
    ASSERT_EQ(rank.scores.size(), 2) << rank.error.toStdString();
    EXPECT_GT(rank.scores[0], rank.scores[1]);
    EXPECT_EQ(adapter->indexedRank("спорт", blocks, {"2"}).scores.size(), 1);
    EXPECT_EQ(adapter->request("status")["count"].toInt(), 2);
    EXPECT_EQ(adapter->request("rebuild")["count"].toInt(-1), 0);
  }
}
TEST(Semantic, Library) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository repo;
    ASSERT_TRUE(repo.open(dir.filePath("notes.sqlite")));
    ASSERT_EQ(addSamples(repo), 12);
  }
  {
    PluginManager manager(dir.filePath("plugins.ini"));
    auto root = qEnvironmentVariable("YAN_SEARCH_BUILD");
    if (root.isEmpty()) {
      setup(dir);
      environment(manager);
    } else {
      ASSERT_TRUE(PluginPackage::install(root + "/SemanticSearch.yanplugin",
                                         dir.filePath("plugins"))
                      .isEmpty());
      auto data = manager.dataDir(kId);
      QDir().mkpath(data);
      ASSERT_TRUE(QFile::link(root + "/venv", data + "/venv"));
    }
    manager.scan(dir.filePath("plugins"));
    ASSERT_TRUE(manager.enable(kId));
    if (!root.isEmpty()) {
      auto result = manager.adapter(kId)->request(
          "selectModel", {{"model", "e5"}, {"path", root + "/models/e5"}},
          120000);
      ASSERT_FALSE(result.contains("error"))
          << result["error"].toString().toStdString();
    }
  }
  MainWindow w(dir.path());
  w.show();
  QApplication::processEvents();
  auto* mode = w.findChild<QPushButton*>("semanticSearch");
  ASSERT_TRUE(mode && mode->isVisible());
  auto* field = w.findChild<QLineEdit*>("librarySearch");
  ASSERT_TRUE(field);
  field->setText("как освободить память автоматически");
  mode->click();
  QElapsedTimer time;
  time.start();
  QStringList titles;
  while (time.elapsed() < 60000 && titles.isEmpty()) {
    QApplication::processEvents();
    for (auto* b : w.findChildren<QPushButton*>("tile"))
      if (b->isVisible()) titles << b->accessibleName();
    QThread::msleep(10);
  }
  ASSERT_FALSE(titles.isEmpty());
  EXPECT_EQ(titles.first(), "Умные указатели")
      << titles.join(", ").toStdString();
  EXPECT_LE(titles.size(), 10);
  for (int i = 0; i < 8; i++) QApplication::processEvents();
  QList<QRect> positions;
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible()) {
      for (auto rect : positions) EXPECT_FALSE(rect.intersects(b->geometry()));
      positions << b->geometry();
    }
  auto out = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
  if (!out.isEmpty()) w.grab().save(out + "/semantic.png");
  auto percentages = [&] {
    QStringList result;
    for (auto* badge : w.findChildren<QLabel*>("similarityBadge"))
      if (badge->isVisible()) result << badge->text();
    return result;
  };
  auto scores = percentages();
  ASSERT_EQ(scores.size(), titles.size());
  double previous = 101;
  for (auto score : scores) {
    EXPECT_TRUE(score.endsWith('%'));
    bool ok = false;
    double value =
        QLocale(QLocale::Russian).toDouble(score.chopped(1).trimmed(), &ok);
    EXPECT_TRUE(ok);
    EXPECT_LE(value, previous);
    previous = value;
  }
  QPushButton* list = nullptr;
  for (auto* button : w.findChildren<QPushButton*>())
    if (button->accessibleName() == "Список" && button->isVisible())
      list = button;
  ASSERT_TRUE(list);
  list->click();
  for (int i = 0; i < 8; ++i) QApplication::processEvents();
  EXPECT_EQ(percentages(), scores);
  if (!out.isEmpty()) w.grab().save(out + "/semantic-list.png");
  QString last = titles.last();
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible() && b->accessibleName() == last) {
      auto* pin = b->findChild<QPushButton*>();
      ASSERT_TRUE(pin);
      pin->click();
      break;
    }
  for (int i = 0; i < 6; i++) QApplication::processEvents();
  auto pinned = percentages();
  ASSERT_EQ(pinned.size(), scores.size());
  EXPECT_EQ(pinned.first(), scores.last());
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible()) {
      EXPECT_EQ(b->accessibleName(), last);
      break;
    }
  field->setText("#память");
  w.showLibrary();
  QApplication::processEvents();
  int count = 0;
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible()) ++count;
  EXPECT_EQ(count, 1);
  EXPECT_TRUE(percentages().isEmpty());
  field->setText("почему объект уничтожается");
  w.showLibrary();
  QEventLoop loop;
  QTimer::singleShot(320, &loop, &QEventLoop::quit);
  loop.exec();
  w.showPlugins();
  for (int i = 0; i < 8; i++) QApplication::processEvents();
  if (!out.isEmpty()) w.grab().save(out + "/semantic-plugins.png");
  for (auto* view : w.findChildren<QWidget*>())
    if (auto* m = dynamic_cast<PluginManagerView*>(view))
      m->setEnabledForPlugin(kId, false);
  w.showLibrary();
  EXPECT_TRUE(mode->isHidden());
  EXPECT_FALSE(mode->isChecked());
  field->setText("#память");
  w.showLibrary();
  QApplication::processEvents();
  w.close();
}
}  // namespace blocknote
