#include "blocknote/Repository.hpp"

#include <QDateTime>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <utility>

#include "blocknote/Media.hpp"

namespace blocknote {
namespace {

void closeConnection(QSqlDatabase& db) {
  if (!db.isValid()) return;
  const QString name = db.connectionName();
  db.close();
  db = QSqlDatabase();
  QSqlDatabase::removeDatabase(name);
}

bool finish(QSqlDatabase& db, QString& error) {
  if (error.isEmpty()) {
    if (db.commit()) return true;
    error = db.lastError().text();
  }
  db.rollback();
  return false;
}

bool execute(QSqlDatabase& db, const QString& sql, QString& error,
             const QVariantList& args = {}) {
  QSqlQuery q(db);
  if (q.prepare(sql)) {
    for (const auto& arg : args) q.addBindValue(arg);
    if (q.exec()) return true;
  }
  error = q.lastError().text();
  return false;
}

bool validTagName(const QString& name) {
  return !name.isEmpty() && !name.contains(',') && !name.contains('#');
}

Id ensureStoredTag(QSqlDatabase& db, const QString& name, QString& error,
                   QString* storedName = nullptr) {
  const QString key = name.toCaseFolded();
  if (!execute(db,
               "INSERT INTO tags(name,name_key,color) VALUES(?,?,(SELECT "
               "count(*)%8 FROM tags)) "
               "ON CONFLICT(name_key) DO NOTHING",
               error, {name, key}))
    return 0;
  QSqlQuery q(db);
  q.prepare("SELECT id,name FROM tags WHERE name_key=?");
  q.addBindValue(key);
  if (!q.exec() || !q.next()) {
    error = q.lastError().isValid() ? q.lastError().text()
                                    : QString("Тег не найден.");
    return 0;
  }
  if (storedName) *storedName = q.value(1).toString();
  return q.value(0).toLongLong();
}

QStringList splitTags(const QString& csv) {
  const QRegularExpression separators("[,#]");
  QStringList names;
  for (const QString& part : csv.split(separators, Qt::SkipEmptyParts)) {
    const QString name = part.trimmed();
    if (!name.isEmpty()) names.push_back(name);
  }
  return names;
}

bool writeTags(QSqlDatabase& db, Id blockId, const QString& csv,
               QString& error) {
  QSet<Id> seen;
  QStringList names;
  for (const QString& name : splitTags(csv)) {
    QString storedName;
    const Id id = ensureStoredTag(db, name, error, &storedName);
    if (!id) return false;
    if (seen.contains(id)) continue;
    if (!execute(db, "INSERT INTO block_tags(block_id,tag_id) VALUES(?,?)",
                 error, {blockId, id}))
      return false;
    seen.insert(id);
    names.push_back(storedName);
  }
  const QString normalized = names.join(", ");
  if (normalized.isEmpty() && csv.isEmpty()) return true;
  return execute(db, "UPDATE blocks SET tags=coalesce(?,'') WHERE id=?", error,
                 {normalized, blockId});
}

bool migrateV3(QSqlDatabase& db, QString& error) {
  if (!execute(db,
               "CREATE TABLE tags (id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "name TEXT NOT NULL,name_key TEXT NOT NULL UNIQUE,"
               "color INTEGER NOT NULL DEFAULT 0 CHECK(color BETWEEN 0 AND 7))",
               error) ||
      !execute(
          db,
          "CREATE TABLE block_tags ("
          "block_id INTEGER NOT NULL REFERENCES blocks(id) ON DELETE CASCADE,"
          "tag_id INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE,"
          "PRIMARY KEY(block_id,tag_id))",
          error) ||
      !execute(db, "CREATE INDEX block_tags_tag ON block_tags(tag_id)", error))
    return false;

  QSqlQuery q(db);
  if (!q.exec("SELECT id,kind,markdown,task_checked,image_file,image_caption,"
              "image_width FROM blocks WHERE kind IN ('task','image')")) {
    error = q.lastError().text();
    return false;
  }
  QVector<std::pair<Id, QString>> converted;
  while (q.next()) {
    const QString markdown =
        q.value(1).toString() == "task"
            ? legacyTaskMarkdown(q.value(2).toString(), q.value(3).toBool())
            : legacyImageMarkdown(q.value(4).toString(), q.value(5).toString(),
                                  q.value(6).toInt());
    converted.push_back({q.value(0).toLongLong(), markdown});
  }
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }
  q.finish();
  for (const auto& [id, markdown] : converted) {
    if (!execute(db,
                 "UPDATE blocks SET kind='text',markdown=coalesce(?,'') "
                 "WHERE id=?",
                 error, {markdown, id}))
      return false;
  }

  if (!q.exec("SELECT id,tags FROM blocks WHERE tags<>'' ORDER BY id")) {
    error = q.lastError().text();
    return false;
  }
  QVector<std::pair<Id, QString>> oldTags;
  while (q.next())
    oldTags.push_back({q.value(0).toLongLong(), q.value(1).toString()});
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }
  q.finish();
  for (const auto& [id, csv] : oldTags) {
    if (!writeTags(db, id, csv, error)) return false;
  }
  return execute(db, "PRAGMA user_version=3", error);
}

// Порядок соседей фиксируем до замены старых узлов контейнерами.
bool migrate(QSqlDatabase& db, QString& error) {
  if (!execute(db,
               "WITH positions AS MATERIALIZED ("
               "SELECT id, row_number() OVER (PARTITION BY parent_id "
               "ORDER BY sort_order,id) AS pos FROM blocks) "
               "UPDATE blocks SET sort_order=(SELECT pos FROM positions "
               "WHERE positions.id=blocks.id)",
               error))
    return false;
  if (!execute(db, "UPDATE blocks SET kind='group' WHERE parent_id IS NULL",
               error))
    return false;
  if (!execute(
          db,
          "INSERT INTO blocks(parent_id,sort_order,title,markdown,updated_at) "
          "SELECT id,0,'',markdown,updated_at FROM blocks "
          "WHERE parent_id IS NULL AND markdown<>''",
          error))
    return false;
  if (!execute(db, "UPDATE blocks SET markdown='' WHERE parent_id IS NULL",
               error))
    return false;

  QSqlQuery q(db);
  if (!q.exec("SELECT DISTINCT parent_id FROM blocks WHERE parent_id IN "
              "(SELECT id FROM blocks WHERE parent_id IS NOT NULL)")) {
    error = q.lastError().text();
    return false;
  }
  QVector<Id> parents;
  while (q.next()) parents.push_back(q.value(0).toLongLong());
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }
  for (Id id : parents) {
    // Ссылка по прежнему ID по-прежнему указывает на текст.
    QSqlQuery group(db);
    group.prepare(
        "INSERT INTO blocks(parent_id,sort_order,title,kind,updated_at) "
        "SELECT parent_id,sort_order,'','group',updated_at "
        "FROM blocks WHERE id=?");
    group.addBindValue(id);
    if (!group.exec()) {
      error = group.lastError().text();
      return false;
    }
    const Id groupId = group.lastInsertId().toLongLong();
    if (!execute(db, "UPDATE blocks SET parent_id=? WHERE parent_id=?", error,
                 {groupId, id}))
      return false;
    if (!execute(db, "UPDATE blocks SET parent_id=?,sort_order=0 WHERE id=?",
                 error, {groupId, id}))
      return false;
  }
  return true;
}

bool setup(QSqlDatabase& db, Id& next, QString& error) {
  QSqlQuery q(db);
  if (!q.exec("PRAGMA user_version") || !q.next()) {
    error = q.lastError().text();
    return false;
  }
  const int version = q.value(0).toInt();
  if (version > 3) {
    error = "Эта база создана более новой версией Yet Another Notebook.";
    return false;
  }
  q.finish();
  if (!execute(
          db,
          "CREATE TABLE IF NOT EXISTS blocks ("
          "id INTEGER PRIMARY KEY AUTOINCREMENT,"
          "parent_id INTEGER REFERENCES blocks(id) ON DELETE CASCADE,"
          "sort_order INTEGER NOT NULL DEFAULT 0,title TEXT NOT NULL,"
          "markdown TEXT NOT NULL DEFAULT '',tags TEXT NOT NULL DEFAULT '',"
          "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
          "kind TEXT NOT NULL DEFAULT 'text',language TEXT NOT NULL DEFAULT "
          "'')",
          error))
    return false;
  if (!q.exec("PRAGMA table_info(blocks)")) {
    error = q.lastError().text();
    return false;
  }
  QSet<QString> columns;
  while (q.next()) columns.insert(q.value(1).toString());
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }
  q.finish();
  if (!columns.contains("sort_order") &&
      !execute(
          db,
          "ALTER TABLE blocks ADD COLUMN sort_order INTEGER NOT NULL DEFAULT 0",
          error))
    return false;
  if (!columns.contains("language") &&
      !execute(
          db, "ALTER TABLE blocks ADD COLUMN language TEXT NOT NULL DEFAULT ''",
          error))
    return false;
  if (!columns.contains("kind")) {
    if (!execute(
            db,
            "ALTER TABLE blocks ADD COLUMN kind TEXT NOT NULL DEFAULT 'text'",
            error) ||
        !migrate(db, error))
      return false;
  }
  const QString newColumns[] = {
      "deleted INTEGER NOT NULL DEFAULT 0",
      "image_file TEXT NOT NULL DEFAULT ''",
      "image_caption TEXT NOT NULL DEFAULT ''",
      "image_width INTEGER NOT NULL DEFAULT 560",
      "task_checked INTEGER NOT NULL DEFAULT 0",
  };
  for (const QString& definition : newColumns) {
    if (!columns.contains(definition.section(' ', 0, 0)) &&
        !execute(db, "ALTER TABLE blocks ADD COLUMN " + definition, error))
      return false;
  }
  if (!execute(db,
               "CREATE INDEX IF NOT EXISTS blocks_parent_order ON "
               "blocks(parent_id,sort_order,id)",
               error) ||
      (version < 3 && !migrateV3(db, error)))
    return false;
  QString sql = "SELECT coalesce(max(id),0) FROM blocks";
  if (!q.exec("SELECT 1 FROM sqlite_master WHERE name='sqlite_sequence'")) {
    error = q.lastError().text();
    return false;
  }
  if (q.next()) {
    sql += " UNION ALL SELECT seq FROM sqlite_sequence WHERE name='blocks'";
  }
  if (!q.exec(sql)) {
    error = q.lastError().text();
    return false;
  }
  next = 1;
  while (q.next()) next = std::max(next, q.value(0).toLongLong() + 1);
  return true;
}

bool readChildren(QSqlDatabase& db, CompositeBlock& parent, QString& error) {
  QSqlQuery q(db);
  q.prepare(
      "SELECT id,kind,title,tags,markdown,language FROM blocks "
      "WHERE parent_id=? ORDER BY sort_order,id");
  q.addBindValue(parent.id);
  if (!q.exec()) {
    error = q.lastError().text();
    return false;
  }
  while (q.next()) {
    Id id = q.value(0).toLongLong();
    QString kind = q.value(1).toString();
    Ptr child;
    if (kind == "group") {
      auto group = std::make_unique<CompositeBlock>(id);
      if (!readChildren(db, *group, error)) return false;
      child = std::move(group);
    } else if (kind == "code") {
      auto code = std::make_unique<CodeBlock>(id);
      code->code = q.value(4).toString();
      code->language = q.value(5).toString();
      child = std::move(code);
    } else if (kind == "text") {
      auto text = std::make_unique<TextBlock>(id);
      text->markdown = q.value(4).toString();
      child = std::move(text);
    } else {
      error = "Неизвестный тип блока: " + kind;
      return false;
    }
    child->title = q.value(2).toString();
    child->tags = q.value(3).toString();
    parent.children.push_back(std::move(child));
  }
  if (q.lastError().isValid()) error = q.lastError().text();
  return error.isEmpty();
}

bool writeBlock(QSqlDatabase& db, const Block& block, Id parent, int position,
                const QString& updatedAt, Id& next, QString& error) {
  if (block.id <= 0) {
    error = "Недопустимый идентификатор блока.";
    return false;
  }
  QString kind = "group", content, language;
  if (block.kind() == Kind::Text) {
    kind = "text";
    content = static_cast<const TextBlock&>(block).markdown;
  } else if (block.kind() == Kind::Code) {
    kind = "code";
    const auto& code = static_cast<const CodeBlock&>(block);
    content = code.code;
    language = code.language;
  }
  if (!execute(db,
               "INSERT INTO "
               "blocks(id,parent_id,sort_order,kind,title,markdown,language,"
               "updated_at) "
               "VALUES(?,?,?,?,coalesce(?,''),coalesce(?,''),coalesce(?,''),?)",
               error,
               {block.id, parent ? QVariant(parent) : QVariant(), position,
                kind, block.title, content, language, updatedAt}))
    return false;
  if (!writeTags(db, block.id, block.tags, error)) return false;
  next = std::max(next, block.id + 1);
  if (block.kind() == Kind::Group) {
    int index = 0;
    for (const auto& child :
         static_cast<const CompositeBlock&>(block).children) {
      if (!child) {
        error = "Пустой указатель на блок.";
        return false;
      }
      if (!writeBlock(db, *child, block.id, index++, updatedAt, next, error))
        return false;
    }
  }
  return true;
}

std::unique_ptr<Note> readNote(QSqlDatabase& db, const QSqlQuery& row,
                               QString& error) {
  auto note = std::make_unique<Note>();
  note->root.id = row.value(0).toLongLong();
  note->root.title = row.value(1).toString();
  note->root.tags = row.value(2).toString();
  QString updatedAt = row.value(3).toString();
  // CURRENT_TIMESTAMP в прежней схеме хранил UTC без указания пояса.
  if (updatedAt.size() == 19) {
    updatedAt[10] = 'T';
    updatedAt += 'Z';
  }
  note->updatedAt = QDateTime::fromString(updatedAt, Qt::ISODateWithMs)
                        .toUTC()
                        .toString(Qt::ISODateWithMs);
  if (!readChildren(db, note->root, error)) return nullptr;
  return note;
}

std::vector<std::unique_ptr<Note>> readNotes(QSqlDatabase& db, bool deleted,
                                             QString& error) {
  QSqlQuery q(db);
  q.prepare(
      "SELECT id,title,tags,updated_at FROM blocks WHERE parent_id IS NULL "
      "AND deleted=? ORDER BY julianday(updated_at) DESC,id DESC");
  q.addBindValue(deleted);
  if (!q.exec()) {
    error = q.lastError().text();
    return {};
  }
  std::vector<std::unique_ptr<Note>> notes;
  while (q.next()) {
    auto note = readNote(db, q, error);
    if (!note) return {};
    notes.push_back(std::move(note));
  }
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return {};
  }
  return notes;
}

bool setDeleted(QSqlDatabase& db, Id id, bool deleted, QString& error) {
  QSqlQuery q(db);
  q.prepare(
      "UPDATE blocks SET deleted=? WHERE id=? AND parent_id IS NULL "
      "AND deleted=?");
  q.addBindValue(deleted);
  q.addBindValue(id);
  q.addBindValue(!deleted);
  if (!q.exec())
    error = q.lastError().text();
  else if (q.numRowsAffected() != 1)
    error = "Заметка не найдена.";
  return error.isEmpty();
}

bool updateStoredTag(QSqlDatabase& db, Id id, const QString& name, int color,
                     QString& error) {
  QSqlQuery q(db);
  q.prepare("SELECT name_key FROM tags WHERE id=?");
  q.addBindValue(id);
  if (!q.exec() || !q.next()) {
    error = q.lastError().isValid() ? q.lastError().text()
                                    : QString("Тег не найден.");
    return false;
  }
  const QString oldKey = q.value(0).toString();
  const QString newKey = name.toCaseFolded();
  q.finish();

  q.prepare("SELECT id FROM tags WHERE name_key=? AND id<>?");
  q.addBindValue(newKey);
  q.addBindValue(id);
  if (!q.exec() || q.next() || q.lastError().isValid()) {
    error = q.lastError().isValid()
                ? q.lastError().text()
                : QString("Тег с таким именем уже существует.");
    return false;
  }
  q.finish();
  if (!execute(db, "UPDATE tags SET name=?,name_key=?,color=? WHERE id=?",
               error, {name, newKey, color, id}))
    return false;

  q.prepare(
      "SELECT blocks.id,blocks.tags FROM block_tags "
      "JOIN blocks ON blocks.id=block_tags.block_id WHERE tag_id=?");
  q.addBindValue(id);
  if (!q.exec()) {
    error = q.lastError().text();
    return false;
  }
  QVector<std::pair<Id, QString>> changes;
  while (q.next()) {
    QStringList names = splitTags(q.value(1).toString());
    for (QString& part : names) {
      if (part.toCaseFolded() == oldKey) part = name;
    }
    changes.push_back({q.value(0).toLongLong(), names.join(", ")});
  }
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }
  q.finish();
  for (const auto& [blockId, tags] : changes) {
    if (!execute(db, "UPDATE blocks SET tags=? WHERE id=?", error,
                 {tags, blockId}))
      return false;
  }
  return true;
}

}  // namespace

SQLiteNoteRepository::~SQLiteNoteRepository() {
  closeConnection(db_);
}

bool SQLiteNoteRepository::open(QString path) {
  error.clear();
  closeConnection(db_);
  db_ = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
  db_.setDatabaseName(path);
  if (!db_.open()) {
    error = db_.lastError().text();
    return false;
  }
  if (!execute(db_, "PRAGMA foreign_keys=ON", error) || !db_.transaction()) {
    if (error.isEmpty()) error = db_.lastError().text();
    db_.close();
    return false;
  }
  if (!setup(db_, next_, error) && error.isEmpty())
    error = "Ошибка подготовки базы.";
  if (finish(db_, error)) return true;
  db_.close();
  return false;
}

std::unique_ptr<Note> SQLiteNoteRepository::load(Id id) {
  error.clear();
  QSqlQuery q(db_);
  q.prepare(
      "SELECT id,title,tags,updated_at FROM blocks WHERE id=? "
      "AND parent_id IS NULL AND deleted=0");
  q.addBindValue(id);
  if (!q.exec() || !q.next()) {
    error = q.lastError().isValid() ? q.lastError().text()
                                    : QString("Заметка не найдена.");
    return nullptr;
  }
  return readNote(db_, q, error);
}

std::vector<std::unique_ptr<Note>> SQLiteNoteRepository::list() {
  error.clear();
  return readNotes(db_, false, error);
}

std::vector<std::unique_ptr<Note>> SQLiteNoteRepository::trash() {
  error.clear();
  return readNotes(db_, true, error);
}

bool SQLiteNoteRepository::save(const Note& note) {
  error.clear();
  if (!db_.transaction()) {
    error = db_.lastError().text();
    return false;
  }
  // При любой ошибке вставки откат восстанавливает всё старое дерево.
  Id next = next_;
  if (execute(db_,
              "DELETE FROM blocks WHERE id=? AND parent_id IS NULL AND "
              "deleted=0",
              error, {note.root.id})) {
    const QString updatedAt =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    writeBlock(db_, note.root, 0, 0, updatedAt, next, error);
  }
  if (!finish(db_, error)) return false;
  next_ = next;
  return true;
}

QVector<Tag> SQLiteNoteRepository::tags() {
  error.clear();
  QSqlQuery q(db_);
  if (!q.exec("SELECT id,name,color FROM tags ORDER BY name_key")) {
    error = q.lastError().text();
    return {};
  }
  QVector<Tag> tags;
  while (q.next()) {
    tags.push_back(
        {q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toInt()});
  }
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return {};
  }
  return tags;
}

Id SQLiteNoteRepository::ensureTag(QString name) {
  error.clear();
  name = name.trimmed();
  if (name.isEmpty()) return 0;
  if (!validTagName(name)) {
    error = "В имени тега нельзя использовать запятые и #.";
    return 0;
  }
  if (!db_.transaction()) {
    error = db_.lastError().text();
    return 0;
  }
  const Id id = ensureStoredTag(db_, name, error);
  return finish(db_, error) ? id : 0;
}

bool SQLiteNoteRepository::editTag(Id id, QString name, int color) {
  error.clear();
  name = name.trimmed();
  if (!validTagName(name)) {
    error = "Укажите имя тега без запятых и #.";
    return false;
  }
  if (color < 0 || color > 7) {
    error = "Недопустимый цвет тега.";
    return false;
  }
  if (!db_.transaction()) {
    error = db_.lastError().text();
    return false;
  }
  updateStoredTag(db_, id, name, color, error);
  return finish(db_, error);
}

bool SQLiteNoteRepository::remove(Id id) {
  error.clear();
  return setDeleted(db_, id, true, error);
}

bool SQLiteNoteRepository::restore(Id id) {
  error.clear();
  return setDeleted(db_, id, false, error);
}
}  // namespace blocknote
