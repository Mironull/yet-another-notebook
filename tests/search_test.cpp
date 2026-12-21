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
namespace blocknote {
TEST(Search, PinGroupsAndDates) {
  QVector<Hit> rows = {{1, 0, {}, {}, {}, "2026-01-01T00:00:00Z", 0.9f},
                       {2, 0, {}, {}, {}, "2026-02-01T00:00:00.100Z", 0.7f},
                       {3, 0, {}, {}, {}, "2026-03-01T00:00:00Z", 0.8f},
                       {4, 0, {}, {}, {}, "2026-01-01T00:00:00Z", 0.6f}};
  auto ids = [&](LibraryOrder order) {
    orderHits(rows, {1, 2}, order);
    QList<Id> out;
    for (auto h : rows) out << h.id;
    return out;
  };
  EXPECT_EQ(ids(LibraryOrder::Newest), (QList<Id>{2, 1, 3, 4}));
  EXPECT_EQ(ids(LibraryOrder::Oldest), (QList<Id>{1, 2, 4, 3}));
  EXPECT_EQ(ids(LibraryOrder::Similarity), (QList<Id>{1, 2, 3, 4}));
}
TEST(Search, MissingAndEqualDates) {
  QVector<Hit> rows = {{1, 0, {}, {}, {}, "2026-01-01T00:00:00Z"},
                       {3, 0, {}, {}, {}, ""},
                       {2, 0, {}, {}, {}, "2026-01-01T00:00:00Z"}};
  for (auto order : {LibraryOrder::Newest, LibraryOrder::Oldest}) {
    orderHits(rows, {}, order);
    EXPECT_EQ(rows.first().id, 2);
    EXPECT_EQ(rows.last().id, 3);
  }
}
}  // namespace blocknote
