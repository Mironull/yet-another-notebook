#pragma once
#include <QSqlDatabase>

#include "blocknote/Note.hpp"
namespace blocknote {
class INoteRepository {
 public:
  virtual ~INoteRepository() = default;
  virtual std::unique_ptr<Note> load(Id) = 0;
  virtual std::vector<std::unique_ptr<Note>> list() = 0;
  virtual bool save(const Note&) = 0;
  virtual bool remove(Id) = 0;
  virtual Id nextId() = 0;
  QString error;
};
class SQLiteNoteRepository : public INoteRepository {
  QSqlDatabase db_;
  Id next_ = 1;

 public:
  ~SQLiteNoteRepository() override;
  bool open(QString path);
  std::unique_ptr<Note> load(Id) override;
  std::vector<std::unique_ptr<Note>> list() override;
  bool save(const Note&) override;
  bool remove(Id) override;
  std::vector<std::unique_ptr<Note>> trash();
  bool restore(Id);
  QVector<Tag> tags();
  Id ensureTag(QString name);
  bool editTag(Id id, QString name, int color);
  Id nextId() override {
    return next_++;
  }
};
}  // namespace blocknote
