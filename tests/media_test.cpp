#include "blocknote/Media.hpp"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
namespace blocknote {
TEST(Media, ImportAndExport) {
  QTemporaryDir dir;
  QString folder = dir.filePath("attachments"), error;
  QImage input(48, 30, QImage::Format_RGB32);
  input.fill(Qt::red);
  auto source = dir.filePath("test.jpg");
  ASSERT_TRUE(input.save(source));
  QMimeData mime;
  mime.setUrls({QUrl::fromLocalFile(source)});
  auto file = importImage(mime, folder, error);
  ASSERT_FALSE(file.isEmpty()) << error.toStdString();
  ASSERT_TRUE(QFile::remove(source));
  EXPECT_EQ(readImage(folder + "/" + file).size(), input.size());
  Note note;
  note.root.title = "Проверка";
  auto task = std::make_unique<TextBlock>(2);
  task->markdown = legacyTaskMarkdown("Сделано", true);
  note.root.children.push_back(std::move(task));
  auto image = std::make_unique<TextBlock>(3);
  image->markdown = legacyImageMarkdown(file, "Пример", 560);
  note.root.children.push_back(std::move(image));
  QFile md(dir.filePath("note.md")), pdf(dir.filePath("note.pdf"));
  ASSERT_TRUE(exportNote(note, folder, md.fileName(), error))
      << error.toStdString();
  ASSERT_TRUE(md.open(QIODevice::ReadOnly));
  auto content = md.readAll();
  EXPECT_TRUE(content.contains("[x]"));
  EXPECT_TRUE(content.contains("![Пример]"));
  EXPECT_TRUE(content.contains("attachments-"));
  ASSERT_TRUE(exportNote(note, folder, pdf.fileName(), error))
      << error.toStdString();
  ASSERT_TRUE(pdf.open(QIODevice::ReadOnly));
  EXPECT_TRUE(pdf.readAll().startsWith("%PDF"));
}
TEST(Media, SvgAndInvalidInput) {
  QTemporaryDir dir;
  QMimeData mime;
  QString error;
  mime.setData(
      "image/svg+xml",
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="80" height="40"><rect width="80" height="40" fill="red"/></svg>)");
  auto file = importImage(mime, dir.path(), error);
  ASSERT_FALSE(file.isEmpty());
  EXPECT_EQ(readImage(dir.filePath(file)).size(), QSize(80, 40));
  mime.setData("image/svg+xml", "<svg><image href='file:///x'/></svg>");
  EXPECT_TRUE(importImage(mime, dir.path(), error).isEmpty());
  mime.setData("image/svg+xml", "invalid");
  EXPECT_TRUE(importImage(mime, dir.path(), error).isEmpty());
}
}  // namespace blocknote
namespace blocknote {
TEST(Media, MissingImagePreservesExport) {
  QTemporaryDir dir;
  Note note;
  auto block = std::make_unique<TextBlock>(2);
  block->markdown = legacyImageMarkdown("absent.png", "", 560);
  note.root.children.push_back(std::move(block));
  QFile file(dir.filePath("note.md"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("previous");
  file.close();
  QString error;
  EXPECT_FALSE(exportNote(note, dir.path(), file.fileName(), error));
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), "previous");
}
}  // namespace blocknote
