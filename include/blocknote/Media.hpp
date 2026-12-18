#pragma once
#include <QImage>
#include <QMimeData>

#include "blocknote/Note.hpp"
namespace blocknote {
struct Attachment {
  QString fileName, name, caption;
  int width = 560;
  bool image = false;
  QString url() const;
  QString label() const;
  static Attachment fromUrl(QString url);
};
QString legacyTaskMarkdown(QString markdown, bool checked);
QString legacyImageMarkdown(QString fileName, QString caption, int width);
Attachment importAttachment(const QMimeData& data, QString folder,
                            QString& error);
QString importImage(const QMimeData& data, QString folder, QString& error);
QImage readImage(QString path);
bool exportNote(const Note& note, QString folder, QString destination,
                QString& error);
}  // namespace blocknote
