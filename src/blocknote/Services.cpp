#include "blocknote/Services.hpp"

#include <QDateTime>
#include <QRegularExpression>
#include <algorithm>

namespace blocknote {
namespace {
void collect(const Block& b, QVector<const Block*>& rows) {
  if (auto* group = dynamic_cast<const CompositeBlock*>(&b)) {
    for (auto& item : group->children) collect(*item, rows);
  } else
    rows.append(&b);
}
}  // namespace
void orderHits(QVector<Hit>& hits, const QSet<Id>& pinnedIds,
               LibraryOrder order) {
  std::sort(hits.begin(), hits.end(), [&](const Hit& left, const Hit& right) {
    const bool leftPinned = pinnedIds.contains(left.id);
    const bool rightPinned = pinnedIds.contains(right.id);
    if (leftPinned != rightPinned) return leftPinned;

    if (order == LibraryOrder::Similarity &&
        left.similarity != right.similarity)
      return left.similarity > right.similarity;

    const auto leftDate =
        QDateTime::fromString(left.updatedAt, Qt::ISODateWithMs);
    const auto rightDate =
        QDateTime::fromString(right.updatedAt, Qt::ISODateWithMs);
    if (leftDate.isValid() != rightDate.isValid()) return leftDate.isValid();
    if (leftDate != rightDate)
      return order == LibraryOrder::Oldest ? leftDate < rightDate
                                           : leftDate > rightDate;

    return left.id > right.id;
  });
}

QVector<Hit> KeywordSearch::execute(QString query) {
  QVector<Hit> results;
  QStringList terms;
  auto matches = QRegularExpression(R"rx(#"([^"]+)"|\S+)rx")
                     .globalMatch(query.toCaseFolded());
  while (matches.hasNext()) {
    auto m = matches.next();
    terms << (m.captured(1).isEmpty() ? m.captured()
                                      : "#" + m.captured(1).trimmed());
  }
  for (auto& n : repo.list()) {
    auto& root = n->root;
    QVector<const Block*> rows;
    collect(root, rows);
    QStringList tags;
    QString text = root.title;
    QString preview;
    Id focus = 0;
    auto addTags = [&](QString value) {
      text += " " + value;
      for (auto name : value.toCaseFolded().split(QRegularExpression("[,#]"),
                                                  Qt::SkipEmptyParts))
        tags << name.trimmed();
    };
    addTags(root.tags);
    for (auto* b : rows) {
      auto line = (b->title + " " + b->plainText()).simplified();
      text += " " + line;
      addTags(b->tags);
      if (preview.isEmpty()) preview = line;
      if (!focus)
        for (auto word : terms)
          if (!word.startsWith('#') &&
              line.contains(word, Qt::CaseInsensitive)) {
            focus = b->id;
            const int start =
                qMax(0, int(line.indexOf(word, 0, Qt::CaseInsensitive)) - 34);
            preview = (start ? QString("…") : QString()) + line.mid(start);
            break;
          }
    }
    bool match = true;
    for (auto word : terms)
      if (!(word.startsWith('#') ? tags.contains(word.mid(1))
                                 : text.contains(word, Qt::CaseInsensitive)))
        match = false;
    if (match)
      results.push_back(
          {root.id, focus,
           root.title.trimmed().isEmpty() ? "Без названия" : root.title,
           root.tags, preview.left(120), n->updatedAt});
  }
  return results;
}
bool NoteService::load(Id id) {
  auto result = repo.load(id);
  if (!result) return false;
  note = std::move(result);
  dirty = false;
  return true;
}
bool NoteService::create() {
  auto fresh = std::make_unique<Note>();
  fresh->root.id = repo.nextId();
  fresh->root.children.push_back(std::make_unique<TextBlock>(repo.nextId()));
  if (!repo.save(*fresh)) return false;
  note = std::move(fresh);
  dirty = false;
  return true;
}
bool NoteService::update(Id id, QString value) {
  if (!note) return false;
  auto* b = note->find(id);
  if (auto* t = dynamic_cast<TextBlock*>(b))
    t->markdown = value;
  else if (auto* c = dynamic_cast<CodeBlock*>(b))
    c->code = value;
  else
    return false;
  dirty = true;
  return true;
}
bool NoteService::save() {
  if (!dirty) return true;
  if (!note || !repo.save(*note)) return false;
  dirty = false;
  return true;
}
bool NoteService::remove() {
  if (!note || !repo.remove(note->root.id)) return false;
  note.reset();
  dirty = false;
  return true;
}
AutosaveCoordinator::AutosaveCoordinator(NoteService& s) : service(s) {
  timer.setSingleShot(true);
  timer.setInterval(400);
  QObject::connect(&timer, &QTimer::timeout, &timer, [this] { flush(); });
}
void AutosaveCoordinator::schedule() {
  service.dirty = true;
  timer.start();
}
bool AutosaveCoordinator::flush() {
  timer.stop();
  return service.save();
}
InsertCommand::InsertCommand(Note& n, Id p, int i, Ptr b)
    : note(n), parent(p), id(b->id), pos(i), node(std::move(b)) {}
void InsertCommand::redo() {
  if (!note.insert(parent, pos, node)) setObsolete(true);
}
void InsertCommand::undo() {
  node = note.take(id);
}
DeleteCommand::DeleteCommand(Note& n, Id i)
    : note(n),
      parent(n.parent(i) ? n.parent(i)->id : 0),
      id(i),
      pos(n.index(i)) {}
void DeleteCommand::redo() {
  node = note.take(id);
  if (!node) setObsolete(true);
}
void DeleteCommand::undo() {
  note.insert(parent, pos, node);
}
MoveCommand::MoveCommand(Note& n, Id i, Id p, int where)
    : note(n),
      parent(n.parent(i) ? n.parent(i)->id : 0),
      id(i),
      target(p),
      pos(n.index(i)),
      dest(where) {}
void MoveCommand::redo() {
  if (!note.move(id, target, dest)) setObsolete(true);
}
void MoveCommand::undo() {
  note.move(id, parent, pos);
}
}  // namespace blocknote
