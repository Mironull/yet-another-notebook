#pragma once
#include <memory>
#include <vector>

#include "blocknote/PluginApi.hpp"
namespace blocknote {
using Id = qint64;
struct Tag {
  Id id;
  QString name;
  int color;
};
struct Block {
  explicit Block(Id value) : id(value) {}
  virtual ~Block() = default;
  Id id;
  QString title, tags;
  virtual Kind kind() const = 0;
  virtual QString plainText() const = 0;
};
using Ptr = std::unique_ptr<Block>;
struct TextBlock : Block {
  using Block::Block;
  QString markdown;
  Kind kind() const override {
    return Kind::Text;
  }
  QString plainText() const override;
};
struct CodeBlock : Block {
  using Block::Block;
  QString code, language = "C++";
  Kind kind() const override {
    return Kind::Code;
  }
  QString plainText() const override {
    return code;
  }
};
struct CompositeBlock : Block {
  using Block::Block;
  std::vector<Ptr> children;
  Kind kind() const override {
    return Kind::Group;
  }
  QString plainText() const override;
};
struct Note {
  CompositeBlock root{0};
  QString updatedAt;
  Block* find(Id id);
  CompositeBlock* parent(Id id);
  int index(Id id);
  bool insert(Id parent, int index, Ptr& node);
  Ptr take(Id id);
  bool move(Id id, Id parent, int index);
};
}  // namespace blocknote
