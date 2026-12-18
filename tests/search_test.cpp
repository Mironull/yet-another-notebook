#include <gtest/gtest.h>

#include "blocknote/Services.hpp"
namespace blocknote {
TEST(Search, EmptyLibrary) {
  SQLiteNoteRepository r;
  ASSERT_TRUE(r.open(":memory:"));
  EXPECT_TRUE(KeywordSearch(r).execute("").isEmpty());
}
TEST(Search, BlankTitle) {
  SQLiteNoteRepository r;
  ASSERT_TRUE(r.open(":memory:"));
  NoteService s{r, nullptr};
  ASSERT_TRUE(s.create());
  EXPECT_EQ(KeywordSearch(r).execute("").first().title, "Без названия");
}
TEST(Search, EmptyQuery) {
  SQLiteNoteRepository r;
  ASSERT_TRUE(r.open(":memory:"));
  NoteService s{r, nullptr};
  ASSERT_TRUE(s.create());
  ASSERT_TRUE(s.create());
  EXPECT_EQ(KeywordSearch(r).execute(" ").size(), 2);
}
TEST(Search, MultipleHits) {
  SQLiteNoteRepository r;
  ASSERT_TRUE(r.open(":memory:"));
  Note n;
  n.root.id = 1;
  n.root.tags = "ООП, cpp";
  auto group = std::make_unique<CompositeBlock>(2);
  for (int i : {3, 4}) {
    auto code = std::make_unique<CodeBlock>(i);
    code->code = "virtual";
    group->children.push_back(std::move(code));
  }
  n.root.children.push_back(std::move(group));
  ASSERT_TRUE(r.save(n));
  KeywordSearch search(r);
  EXPECT_EQ(search.execute("#ооп VIRTUAL").size(), 1);
  EXPECT_TRUE(search.execute("#оо").isEmpty());
}
TEST(Search, ReadFailure) {
  SQLiteNoteRepository r;
  KeywordSearch(r).execute("abc");
  EXPECT_FALSE(r.error.isEmpty());
}
}  // namespace blocknote
namespace blocknote {
TEST(Search, LongFragment) {
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(":memory:"));
  Note note;
  note.root.id = 1;
  auto text = std::make_unique<CodeBlock>(2);
  text->code = QString(220, 'x') + " C++ <T> Пример";
  note.root.children.push_back(std::move(text));
  ASSERT_TRUE(db.save(note));
  auto hits = KeywordSearch(db).execute("пример C++");
  ASSERT_EQ(hits.size(), 1);
  EXPECT_TRUE(hits[0].snippet.contains("Пример"));
  EXPECT_EQ(hits[0].block, 2);
}
}  // namespace blocknote
