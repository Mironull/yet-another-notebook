#include <gtest/gtest.h>

#include "blocknote/MainWindow.hpp"
#include "blocknote/SampleNotes.hpp"
namespace blocknote {
namespace {
struct ModelPath {
  ModelPath() {
    qApp->setProperty("semanticModel", QString(SEMANTIC_RES "/model.gguf"));
  }
  ~ModelPath() {
    qApp->setProperty("semanticModel", QVariant());
  }
};
const QString kId = "org.blocknote.semantic";
}  // namespace
TEST(Semantic, Percent) {
  EXPECT_EQ(similarityPercent(0.809f), QStringLiteral("80,9\u00a0%"));
  EXPECT_EQ(similarityPercent(0), QStringLiteral("0,0\u00a0%"));
  EXPECT_EQ(similarityPercent(-0.25f), QStringLiteral("-25,0\u00a0%"));
  EXPECT_EQ(similarityPercent(1.00001f), QStringLiteral("100,0\u00a0%"));
}
TEST(Semantic, RussianRanking) {
  ModelPath path;
  QTemporaryDir dir;
  PluginManager manager(dir.filePath("plugins.ini"));
  manager.scan(dir.path());
  ASSERT_TRUE(manager.enable(kId))
      << manager.installed().first().error.toStdString();
  auto* provider = manager.searchProvider();
  ASSERT_TRUE(provider);
  QStringList texts = {"Путешествие\nБилеты на поезд и бронирование гостиницы",
                       "Спорт\nПробежка в парке и утренняя гимнастика"};
  auto result = provider->rank("где переночевать в поездке", texts);
  ASSERT_EQ(result.scores.size(), 2) << result.error.toStdString();
  EXPECT_GT(result.scores[0], result.scores[1]);
  texts[0] = QString("спорт ").repeated(700) +
             "Поездка в другой город, жильё, бронирование отеля";
  auto second = provider->rank("как снять номер в гостинице", texts);
  ASSERT_EQ(second.scores.size(), 2) << second.error.toStdString();
  EXPECT_GT(second.scores[0], second.scores[1]);
  EXPECT_TRUE(manager.disable(kId));
  EXPECT_FALSE(manager.searchProvider());
}
TEST(Semantic, Library) {
  ModelPath path;
  QTemporaryDir dir;
  {
    SQLiteNoteRepository repo;
    ASSERT_TRUE(repo.open(dir.filePath("notes.sqlite")));
    ASSERT_EQ(addSamples(repo), 12);
  }
  {
    PluginManager manager(dir.filePath("plugins.ini"));
    manager.scan(dir.path());
    ASSERT_TRUE(manager.enable(kId));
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
  while (time.elapsed() < 15000 && titles.isEmpty()) {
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
TEST(Semantic, DamagedModel) {
  ModelPath path;
  QTemporaryDir dir;
  PluginManager manager(dir.filePath("plugins.ini"));
  manager.scan(dir.path());
  QFile bad(dir.filePath("model.gguf"));
  ASSERT_TRUE(bad.open(QIODevice::WriteOnly));
  bad.write("invalid");
  bad.close();
  ASSERT_TRUE(QFile::copy(SEMANTIC_RES "/tokenizer.json",
                          dir.filePath("tokenizer.json")));
  qApp->setProperty("semanticModel", bad.fileName());
  ASSERT_TRUE(manager.enable(kId));
  auto* provider = manager.searchProvider();
  ASSERT_TRUE(provider);
  auto result = provider->rank("память", {"указатели"});
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_TRUE(result.scores.isEmpty());
  EXPECT_TRUE(manager.disable(kId));
}
}  // namespace blocknote
