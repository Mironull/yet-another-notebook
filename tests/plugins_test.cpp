#include <gtest/gtest.h>

#include <QTemporaryDir>

#include "blocknote/PluginManager.hpp"
namespace blocknote {
TEST(Plugins, MissingDirectory) {
  QTemporaryDir d;
  PluginManager m(d.filePath("settings"));
  m.scan(d.filePath("missing"));
  EXPECT_TRUE(m.installed().isEmpty());
}
TEST(Plugins, DuplicateId) {
  QTemporaryDir d;
  PluginManager m(d.filePath("settings"));
  for (auto f : {"a.so", "b.so"})
    ASSERT_TRUE(QFile::copy(LINE_PLUGIN, d.filePath(f)));
  m.scan(d.path());
  ASSERT_EQ(m.installed().size(), 2);
  for (auto info : m.installed()) EXPECT_EQ(info.state, "Ошибка");
}
TEST(Plugins, InvalidModule) {
  QTemporaryDir d;
  PluginManager m(d.filePath("settings"));
  QFile f(d.filePath("bad.so"));
  ASSERT_TRUE(f.open(QIODevice::WriteOnly));
  f.write("broken");
  f.close();
  m.scan(d.path());
  ASSERT_EQ(m.installed().size(), 1);
  EXPECT_FALSE(m.installed().first().error.isEmpty());
}
TEST(Plugins, Reenable) {
  QTemporaryDir d;
  ASSERT_TRUE(QFile::copy(LINE_PLUGIN, d.filePath("lines.so")));
  for (int pass = 0; pass < 2; ++pass) {
    PluginManager m(d.filePath("settings"));
    m.scan(d.path());
    ASSERT_EQ(m.installed().size(), 1);
    auto info = m.installed().first();
    if (pass)
      EXPECT_EQ(info.state, "Включён");
    else
      EXPECT_EQ(info.state, "Выключен");
    ASSERT_TRUE(m.enable(info.id)) << info.error.toStdString();
    m.scan(d.path());
    EXPECT_EQ(m.context.actions().size(), 1);
    EXPECT_TRUE(m.disable(info.id));
    EXPECT_TRUE(m.enable(info.id));
    EXPECT_EQ(m.context.actions().size(), 1);
  }
}
TEST(Plugins, StaleAction) {
  QTemporaryDir d;
  PluginManager m(d.filePath("settings"));
  ASSERT_TRUE(QFile::copy(LINE_PLUGIN, d.filePath("demo.so")));
  m.scan(d.path());
  ASSERT_TRUE(m.enable("org.blocknote.lines"));
  Snapshot b{1, Kind::Code, "C++", "one\ntwo"};
  QString key = "org.blocknote.lines.lines";
  auto result = m.context.invoke(key, b);
  EXPECT_TRUE(result.ok);
  EXPECT_TRUE(result.message.contains("2"));
  b.kind = Kind::Text;
  EXPECT_FALSE(m.context.invoke(key, b).ok);
  b.kind = Kind::Code;
  m.disable("org.blocknote.lines");
  EXPECT_FALSE(m.context.invoke(key, b).ok);
}
}  // namespace blocknote
namespace blocknote {
void checkFault(QString file, QString state) {
  QTemporaryDir dir;
  ASSERT_TRUE(QFile::copy(file, dir.filePath("fault.so")));
  PluginManager m(dir.filePath("settings"));
  m.scan(dir.path());
  ASSERT_EQ(m.installed().size(), 1);
  EXPECT_FALSE(m.enable(m.installed().first().id));
  EXPECT_EQ(m.installed().first().state, state);
  EXPECT_TRUE(m.context.actions().empty());
}
TEST(Plugins, WrongApi) {
  checkFault(wrong_api_file, "Несовместим");
}
TEST(Plugins, DuplicateKey) {
  checkFault(duplicate_key_file, "Ошибка");
}
TEST(Plugins, WrongInterface) {
  checkFault(wrong_interface_file, "Ошибка");
}
TEST(Plugins, PartialInit) {
  checkFault(failed_init_file, "Ошибка");
}
}  // namespace blocknote
