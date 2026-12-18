#include <gtest/gtest.h>

#include <QSqlQuery>
#include <QTemporaryDir>

#include "blocknote/Media.hpp"
#include "blocknote/SampleNotes.hpp"
#include "blocknote/Services.hpp"
namespace blocknote {
TEST(Storage, LegacyMigration) {
  QTemporaryDir dir;
  auto file = dir.filePath("db");
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE", "legacy");
    db.setDatabaseName(file);
    ASSERT_TRUE(db.open());
    QSqlQuery q(db);
    ASSERT_TRUE(q.exec(
        "CREATE TABLE blocks(id INTEGER PRIMARY KEY AUTOINCREMENT,parent_id "
        "INTEGER REFERENCES blocks(id) ON DELETE CASCADE,sort_order INTEGER "
        "DEFAULT 0,title TEXT NOT NULL,markdown TEXT NOT NULL DEFAULT '',tags "
        "TEXT DEFAULT '',updated_at TEXT DEFAULT CURRENT_TIMESTAMP)"));
    ASSERT_TRUE(q.exec(
        "INSERT INTO blocks(id,parent_id,title,markdown) "
        "VALUES(1,NULL,'Title','intro'),(2,1,'','first'),(3,2,'','second')"));
  }
  QSqlDatabase::removeDatabase("legacy");
  for (int pass = 0; pass < 2; ++pass) {
    SQLiteNoteRepository repo;
    ASSERT_TRUE(repo.open(file)) << repo.error.toStdString();
    auto note = repo.load(1);
    ASSERT_TRUE(note);
    ASSERT_TRUE(note->find(2));
    ASSERT_TRUE(note->find(3));
    EXPECT_EQ(note->root.plainText(), "intro\nfirst\nsecond");
    EXPECT_GT(repo.nextId(), 3);
  }
}
TEST(Storage, RoundTrip) {
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(":memory:"));
  NoteService s{repo, nullptr};
  ASSERT_TRUE(s.create());
  auto id = s.note->root.id;
  s.note->root.title = "ООП";
  auto code = std::make_unique<CodeBlock>(repo.nextId());
  code->code = "print(1)";
  code->language = "Python";
  s.note->root.children.push_back(std::move(code));
  s.dirty = true;
  ASSERT_TRUE(s.save());
  ASSERT_TRUE(s.load(id));
  EXPECT_EQ(s.note->root.title, "ООП");
  ASSERT_EQ(s.note->root.children.size(), 2u);
  EXPECT_EQ(s.note->root.children.back()->plainText(), "print(1)");
  EXPECT_TRUE(s.remove());
  EXPECT_TRUE(repo.list().empty());
}
TEST(Storage, BrokenLink) {
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(":memory:"));
  NoteService s{repo, nullptr};
  ASSERT_TRUE(s.create());
  auto id = s.note->root.id;
  EXPECT_FALSE(s.load(999));
  EXPECT_EQ(s.note->root.id, id);
}
TEST(Storage, WriteFailure) {
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(":memory:"));
  NoteService s{repo, nullptr};
  ASSERT_TRUE(s.create());
  auto id = s.note->root.id;
  s.note->root.children.push_back(std::make_unique<TextBlock>(id));
  s.dirty = true;
  EXPECT_FALSE(s.save());
  EXPECT_TRUE(s.dirty);
  auto old = repo.load(id);
  ASSERT_TRUE(old);
  EXPECT_EQ(old->root.children.size(), 1u);
}
}  // namespace blocknote
namespace blocknote {
TEST(Storage, SamplesPreserveExistingNotes) {
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(":memory:"));
  Note note;
  note.root.id = db.nextId();
  note.root.title = "Наследование";
  note.root.tags = "личное";
  ASSERT_TRUE(db.save(note));
  EXPECT_EQ(addSamples(db), 11);
  EXPECT_EQ(addSamples(db), 0);
  EXPECT_EQ(db.list().size(), 12u);
  auto saved = db.load(note.root.id);
  ASSERT_TRUE(saved);
  EXPECT_EQ(saved->root.tags, "личное");
}
}  // namespace blocknote
namespace blocknote {
TEST(Storage, RestoreNestedMediaAndTask) {
  QTemporaryDir dir;
  auto file = dir.filePath("old");
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE", "old");
    db.setDatabaseName(file);
    ASSERT_TRUE(db.open());
    QSqlQuery q(db);
    ASSERT_TRUE(q.exec(
        "CREATE TABLE blocks(id INTEGER PRIMARY KEY AUTOINCREMENT,parent_id "
        "INTEGER,title TEXT DEFAULT '',tags TEXT DEFAULT '',markdown TEXT "
        "DEFAULT '',updated_at TEXT DEFAULT '2026-01-02 00:00:00',kind "
        "TEXT,deleted "
        "INTEGER DEFAULT 0,image_file TEXT,image_caption TEXT,image_width "
        "INTEGER,task_checked INTEGER)"));
    ASSERT_TRUE(q.exec(
        "INSERT INTO blocks(id,parent_id,kind) "
        "VALUES(1,NULL,'group'),(2,1,'group'),(3,2,'task'),(4,2,'image')"));
    ASSERT_TRUE(
        q.exec("UPDATE blocks SET deleted=1,tags='Учёба, C++' WHERE id=1"));
    ASSERT_TRUE(q.exec(
        "UPDATE blocks SET task_checked=1,markdown='**текст**' WHERE id=3"));
    ASSERT_TRUE(
        q.exec("UPDATE blocks SET "
               "image_file='photo.png',image_caption='Подпись',image_width=370 "
               "WHERE id=4"));
    ASSERT_TRUE(q.exec("PRAGMA user_version=2"));
  }
  QSqlDatabase::removeDatabase("old");
  {
    SQLiteNoteRepository repo;
    ASSERT_TRUE(repo.open(file)) << repo.error.toStdString();
    EXPECT_EQ(repo.trash().size(), 1u);
  }
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(file));
  ASSERT_TRUE(repo.restore(1));
  auto n = repo.load(1);
  ASSERT_TRUE(n);
  EXPECT_EQ(n->updatedAt, "2026-01-02T00:00:00.000Z");
  auto* task = dynamic_cast<TextBlock*>(n->find(3));
  auto* image = dynamic_cast<TextBlock*>(n->find(4));
  ASSERT_TRUE(task && image);
  EXPECT_EQ(task->markdown, "- [x] **текст**");
  EXPECT_EQ(image->markdown, legacyImageMarkdown("photo.png", "Подпись", 370));
  EXPECT_EQ(n->parent(4)->id, 2);
  EXPECT_EQ(repo.tags().size(), 2);
  EXPECT_EQ(KeywordSearch(repo).execute("подпись #C++").size(), 1);
}
TEST(Storage, SharedTags) {
  SQLiteNoteRepository repo;
  ASSERT_TRUE(repo.open(":memory:"));
  Note n;
  n.root.id = 1;
  n.root.tags = "Учёба, учёба, C++";
  ASSERT_TRUE(repo.save(n));
  auto id = repo.ensureTag(" УЧЁБА ");
  ASSERT_GT(id, 0);
  EXPECT_EQ(repo.tags().size(), 2);
  ASSERT_TRUE(repo.remove(1));
  EXPECT_FALSE(repo.editTag(id, "C++", 2));
  ASSERT_TRUE(repo.editTag(id, "Проекты", 4));
  ASSERT_TRUE(repo.restore(1));
  EXPECT_EQ(KeywordSearch(repo).execute("#проект").size(), 0);
  EXPECT_EQ(KeywordSearch(repo).execute("#проекты").size(), 1);
  for (auto t : repo.tags())
    if (t.id == id) EXPECT_EQ(t.color, 4);
}
}  // namespace blocknote
namespace blocknote {
TEST(Storage, TagMigrationRollback) {
  QTemporaryDir dir;
  auto path = dir.filePath("bad.db");
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE", "rollback");
    db.setDatabaseName(path);
    ASSERT_TRUE(db.open());
    QSqlQuery q(db);
    ASSERT_TRUE(
        q.exec("CREATE TABLE blocks(id INTEGER PRIMARY KEY, parent_id INTEGER, "
               "kind TEXT, markdown TEXT, tags TEXT)"));
    ASSERT_TRUE(q.exec("INSERT INTO blocks VALUES(1,NULL,'task','old','')"));
    ASSERT_TRUE(
        q.exec("CREATE TRIGGER stop BEFORE UPDATE ON blocks BEGIN SELECT "
               "RAISE(ABORT,'stop'); END"));
    ASSERT_TRUE(q.exec("PRAGMA user_version=2"));
    {
      SQLiteNoteRepository repo;
      ASSERT_FALSE(repo.open(path));
    }
    ASSERT_TRUE(q.exec("PRAGMA user_version"));
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toInt(), 2);
    ASSERT_TRUE(q.exec("SELECT count(*) FROM sqlite_master WHERE name='tags'"));
    ASSERT_TRUE(q.next());
    EXPECT_EQ(q.value(0).toInt(), 0);
  }
  QSqlDatabase::removeDatabase("rollback");
}
}  // namespace blocknote
