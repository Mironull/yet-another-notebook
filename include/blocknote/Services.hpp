#pragma once
#include <QSet>
#include <QTimer>
#include <QUndoStack>
#include <optional>

#include "blocknote/Repository.hpp"
namespace blocknote {
struct Hit {
  Id id, block;
  QString title, tags, snippet, updatedAt;
  std::optional<float> similarity = std::nullopt;
};
enum class LibraryOrder { Newest, Oldest, Similarity };
void orderHits(QVector<Hit>& hits, const QSet<Id>& pinnedIds,
               LibraryOrder order);
class ISearchStrategy {
 public:
  virtual ~ISearchStrategy() = default;
  virtual QVector<Hit> execute(QString) = 0;
};
struct KeywordSearch : ISearchStrategy {
  INoteRepository& repo;
  explicit KeywordSearch(INoteRepository& r) : repo(r) {}
  QVector<Hit> execute(QString) override;
};
struct SearchService {
  ISearchStrategy& strategy;
  QVector<Hit> search(QString query) {
    return strategy.execute(query);
  }
};
struct NoteService {
  INoteRepository& repo;
  std::unique_ptr<Note> note;
  bool dirty = false;
  bool load(Id);
  bool create();
  bool update(Id, QString);
  bool save();
  bool remove();
};
struct AutosaveCoordinator {
  NoteService& service;
  QTimer timer;
  explicit AutosaveCoordinator(NoteService&);
  void schedule();
  bool flush();
};
class InsertCommand : public QUndoCommand {
  Note& note;
  Id parent, id;
  int pos;
  Ptr node;

 public:
  InsertCommand(Note&, Id, int, Ptr);
  void redo() override;
  void undo() override;
};
class DeleteCommand : public QUndoCommand {
  Note& note;
  Id parent, id;
  int pos;
  Ptr node;

 public:
  DeleteCommand(Note&, Id);
  void redo() override;
  void undo() override;
};
class MoveCommand : public QUndoCommand {
  Note& note;
  Id parent, id, target;
  int pos, dest;

 public:
  MoveCommand(Note&, Id, Id, int);
  void redo() override;
  void undo() override;
};
}  // namespace blocknote
