#pragma once

#include <QSqlDatabase>
#include <QStringList>
#include <QVector>

struct NoteBlock {
    qint64 id = 0;
    qint64 parentId = 0;
    QString title;
    QString markdown;
    QString tags;
};

class NoteStore {
public:
    bool open(QString *error = nullptr);
    QVector<NoteBlock> all(QString *error = nullptr) const;
    bool save(const NoteBlock &block, QString *error = nullptr);
    qint64 create(qint64 parentId, const QString &title, QString *error = nullptr);
    bool moveAfter(qint64 id, qint64 afterId, QString *error = nullptr);
    bool remove(qint64 id, QString *error = nullptr);
    QVector<NoteBlock> search(const QString &query, QString *error = nullptr) const;
private:
    QSqlDatabase db_;
};
