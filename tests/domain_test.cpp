#include <gtest/gtest.h>

#include "blocknote/Services.hpp"
namespace blocknote {
TEST(Tree, InsertAndMove) {
  Note n;
  Ptr a = std::make_unique<TextBlock>(1),
      b = std::make_unique<CompositeBlock>(2);
  ASSERT_TRUE(n.insert(0, 0, a));
  ASSERT_TRUE(n.insert(0, 0, b));
  EXPECT_EQ(n.index(1), 1);
  EXPECT_TRUE(n.move(1, 2, 0));
  EXPECT_EQ(n.parent(1)->id, 2);
}
TEST(Tree, RejectCycle) {
  Note n;
  Ptr a = std::make_unique<CompositeBlock>(1),
      b = std::make_unique<CompositeBlock>(2);
  n.insert(0, 0, a);
  n.insert(1, 0, b);
  EXPECT_FALSE(n.move(1, 2, 0));
  EXPECT_EQ(n.parent(1)->id, 0);
}
TEST(Tree, BadIndex) {
  Note n;
  Ptr a = std::make_unique<TextBlock>(1);
  EXPECT_FALSE(n.insert(0, 1, a));
  EXPECT_TRUE(a);
}
TEST(Tree, LastBlock) {
  Note n;
  Ptr a = std::make_unique<TextBlock>(1);
  n.insert(0, 0, a);
  EXPECT_TRUE(n.take(1));
  EXPECT_TRUE(n.root.children.empty());
}
TEST(History, Insert) {
  Note n;
  QUndoStack h;
  h.push(new InsertCommand(n, 0, 0, std::make_unique<TextBlock>(1)));
  h.undo();
  EXPECT_FALSE(n.find(1));
  h.redo();
  EXPECT_TRUE(n.find(1));
}
TEST(History, Delete) {
  Note n;
  QUndoStack h;
  n.root.children.push_back(std::make_unique<TextBlock>(1));
  h.push(new DeleteCommand(n, 1));
  h.undo();
  EXPECT_TRUE(n.find(1));
  h.redo();
  EXPECT_FALSE(n.find(1));
}
TEST(History, Move) {
  Note n;
  QUndoStack h;
  for (int i : {1, 2})
    n.root.children.push_back(std::make_unique<TextBlock>(i));
  h.push(new MoveCommand(n, 1, 0, 1));
  h.undo();
  EXPECT_EQ(n.index(1), 0);
  h.redo();
  EXPECT_EQ(n.index(1), 1);
}
}  // namespace blocknote
