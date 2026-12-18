#include "notestore.h"

#include <QDir>
#include <QStandardPaths>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

bool NoteStore::open(QString *error) {
    const QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!QDir().mkpath(path)) {
        if (error) *error = QStringLiteral("Не удалось создать папку данных: %1").arg(path);
        return false;
    }
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    db_.setDatabaseName(path + QStringLiteral("/notes.sqlite"));
    if (!db_.open()) {
        if (error) *error = db_.lastError().text();
        return false;
    }
    QSqlQuery q(db_);
    const QStringList statements = {
        QStringLiteral("PRAGMA foreign_keys=ON"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS blocks (id INTEGER PRIMARY KEY AUTOINCREMENT, parent_id INTEGER REFERENCES blocks(id) ON DELETE CASCADE, sort_order INTEGER NOT NULL DEFAULT 0, title TEXT NOT NULL, markdown TEXT NOT NULL DEFAULT '', tags TEXT NOT NULL DEFAULT '', updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)")
    };
    for (const QString &statement : statements) if (!q.exec(statement)) {
        if (error) *error = q.lastError().text();
        return false;
    }
    bool hasSortOrder = false;
    if (q.exec(QStringLiteral("PRAGMA table_info(blocks)"))) while (q.next())
        if (q.value(1).toString() == QStringLiteral("sort_order")) hasSortOrder = true;
    if (!hasSortOrder && !q.exec(QStringLiteral("ALTER TABLE blocks ADD COLUMN sort_order INTEGER NOT NULL DEFAULT 0"))) {
        if (error) *error = q.lastError().text();
        return false;
    }
    return true;
}

QVector<NoteBlock> NoteStore::all(QString *error) const {
    QVector<NoteBlock> result;
    QSqlQuery q(db_);
    if (!q.exec(QStringLiteral("SELECT id, COALESCE(parent_id,0), title, markdown, tags FROM blocks ORDER BY COALESCE(parent_id,0), sort_order, id"))) {
        if (error) *error = q.lastError().text();
        return result;
    }
    while (q.next()) result.push_back({q.value(0).toLongLong(), q.value(1).toLongLong(), q.value(2).toString(), q.value(3).toString(), q.value(4).toString()});
    return result;
}

bool NoteStore::save(const NoteBlock &block, QString *error) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE blocks SET title=?, markdown=?, tags=?, updated_at=CURRENT_TIMESTAMP WHERE id=?"));
    q.addBindValue(block.title); q.addBindValue(block.markdown); q.addBindValue(block.tags); q.addBindValue(block.id);
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}

qint64 NoteStore::create(qint64 parentId, const QString &title, QString *error) {
    QSqlQuery order(db_);
    order.prepare(QStringLiteral("SELECT COALESCE(MAX(sort_order),-1)+1 FROM blocks WHERE parent_id IS ?"));
    order.addBindValue(parentId ? QVariant(parentId) : QVariant());
    if (!order.exec() || !order.next()) { if (error) *error = order.lastError().text(); return 0; }
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("INSERT INTO blocks(parent_id,sort_order,title) VALUES(?,?,?)"));
    q.addBindValue(parentId ? QVariant(parentId) : QVariant()); q.addBindValue(order.value(0).toInt()); q.addBindValue(title);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return 0; }
    return q.lastInsertId().toLongLong();
}

bool NoteStore::moveAfter(qint64 id, qint64 afterId, QString *error) {
    QSqlQuery parentQuery(db_); parentQuery.prepare(QStringLiteral("SELECT parent_id FROM blocks WHERE id=?")); parentQuery.addBindValue(id);
    if (!parentQuery.exec() || !parentQuery.next()) { if (error) *error = parentQuery.lastError().text(); return false; }
    const QVariant parent = parentQuery.value(0);
    QSqlQuery siblings(db_); siblings.prepare(QStringLiteral("SELECT id FROM blocks WHERE parent_id IS ? ORDER BY sort_order,id")); siblings.addBindValue(parent);
    if (!siblings.exec()) { if (error) *error = siblings.lastError().text(); return false; }
    QVector<qint64> ids; while (siblings.next()) ids.push_back(siblings.value(0).toLongLong());
    ids.removeAll(id);
    int target = -1;
    if (afterId) target = ids.indexOf(afterId);
    if (afterId && target < 0) { if (error) *error = QStringLiteral("Блок для вставки рядом не найден"); return false; }
    ids.insert(target + 1, id);
    if (!db_.transaction()) { if (error) *error = db_.lastError().text(); return false; }
    QSqlQuery update(db_); update.prepare(QStringLiteral("UPDATE blocks SET sort_order=? WHERE id=?"));
    for (int i = 0; i < ids.size(); ++i) {
        update.bindValue(0, i); update.bindValue(1, ids.at(i));
        if (!update.exec()) { if (error) *error = update.lastError().text(); db_.rollback(); return false; }
    }
    if (!db_.commit()) { if (error) *error = db_.lastError().text(); db_.rollback(); return false; }
    return true;
}

bool NoteStore::remove(qint64 id, QString *error) {
    QSqlQuery q(db_); q.prepare(QStringLiteral("DELETE FROM blocks WHERE id=?")); q.addBindValue(id);
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}

QVector<NoteBlock> NoteStore::search(const QString &query, QString *error) const {
    QVector<NoteBlock> result;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("SELECT id, COALESCE(parent_id,0), title, markdown, tags FROM blocks WHERE title LIKE ? OR markdown LIKE ? OR tags LIKE ? ORDER BY updated_at DESC"));
    const QString pattern = QStringLiteral("%") + query + QStringLiteral("%");
    q.addBindValue(pattern); q.addBindValue(pattern); q.addBindValue(pattern);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return result; }
    while (q.next()) result.push_back({q.value(0).toLongLong(), q.value(1).toLongLong(), q.value(2).toString(), q.value(3).toString(), q.value(4).toString()});
    return result;
}
