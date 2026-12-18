#include <gtest/gtest.h>

#include <QGuiApplication>

#include "blocknote/Services.hpp"
namespace blocknote {
class QtRuntime : public testing::Environment {
  int argc = 1;
  char name[10] = "blocknote";
  char* argv[2] = {name, nullptr};
  std::unique_ptr<QGuiApplication> app;

 public:
  void SetUp() override {
    app = std::make_unique<QGuiApplication>(argc, argv);
  }
  void TearDown() override {
    app.reset();
  }
};
auto* runtime = testing::AddGlobalTestEnvironment(new QtRuntime);
TEST(Editor, EarlyClose) {
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(":memory:"));
  NoteService s{repo, nullptr};
  ASSERT_TRUE(s.create());
  AutosaveCoordinator autosave(s);
  for (auto value : {"old", "new"}) {
    s.update(s.note->root.children.front()->id, value);
    autosave.schedule();
  }
  EXPECT_TRUE(autosave.flush());
  EXPECT_FALSE(autosave.timer.isActive());
  EXPECT_EQ(repo.load(s.note->root.id)->root.plainText(), "new");
}
TEST(Editor, Markdown) {
  TextBlock t(1);
  t.markdown = "**важное** [ссылка](blocknote://4)";
  EXPECT_EQ(t.plainText(), "важное ссылка");
}
}  // namespace blocknote
