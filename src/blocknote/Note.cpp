#include "blocknote/Note.hpp"

#include <QTextDocument>
namespace blocknote {
QString TextBlock::plainText() const {
  QTextDocument d;
  d.setMarkdown(markdown);
  return d.toPlainText();
}
QString CompositeBlock::plainText() const {
  QStringList lines;
  for (auto& child : children) lines << child->plainText();
  return lines.join('\n');
}
namespace {
CompositeBlock* locate(CompositeBlock& group, Id id) {
  for (auto& node : group.children) {
    if (node->id == id) return &group;
    if (auto* sub = dynamic_cast<CompositeBlock*>(node.get()))
      if (auto* found = locate(*sub, id)) return found;
  }
  return nullptr;
}
}  // namespace
CompositeBlock* Note::parent(Id id) {
  return locate(root, id);
}
int Note::index(Id id) {
  auto* p = parent(id);
  if (p)
    for (size_t i = 0; i < p->children.size(); ++i)
      if (p->children[i]->id == id) return int(i);
  return -1;
}
Block* Note::find(Id id) {
  if (id == root.id) return &root;
  auto* p = parent(id);
  return p ? p->children[index(id)].get() : nullptr;
}
bool Note::insert(Id parentId, int pos, Ptr& node) {
  auto* p = dynamic_cast<CompositeBlock*>(find(parentId));
  if (!node || !p || pos < 0 || size_t(pos) > p->children.size() ||
      find(node->id))
    return false;
  p->children.insert(p->children.begin() + pos, std::move(node));
  return true;
}
Ptr Note::take(Id id) {
  auto* p = parent(id);
  if (!p) return {};
  auto it = p->children.begin() + index(id);
  auto result = std::move(*it);
  p->children.erase(it);
  return result;
}
bool Note::move(Id id, Id target, int pos) {
  auto* p = dynamic_cast<CompositeBlock*>(find(target));
  auto* old = parent(id);
  if (!old || !p || pos < 0 || pos > int(p->children.size()) - (old == p))
    return false;
  for (auto* a = p; a; a = parent(a->id))
    if (a->id == id) return false;
  auto node = take(id);
  return insert(target, pos, node);
}
}  // namespace blocknote
