#include "blocknote/Media.hpp"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

#include "blocknote/Note.hpp"

namespace blocknote {
namespace {
const qint64 kMaxBytes = 20 * 1024 * 1024;
const qint64 kMaxPixels = 16 * 1024 * 1024;

bool validSize(QSize size) {
  return size.isValid() && !size.isEmpty() &&
         qint64(size.width()) * size.height() <= kMaxPixels;
}

bool supported(QString extension) {
  return extension == "png" || extension == "jpg" || extension == "jpeg" ||
         extension == "webp" || extension == "gif" || extension == "svg";
}

bool safeSvg(const QByteArray& contents) {
  const QRegularExpression localReference(
      R"(^url\(\s*#[\w.:-]+\s*\)$)", QRegularExpression::CaseInsensitiveOption);
  QXmlStreamReader xml(contents);
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isDTD() || xml.isEntityReference() || xml.isProcessingInstruction())
      return false;
    if (!xml.isStartElement()) continue;
    if (xml.name() == u"style") return false;
    for (const auto& attribute : xml.attributes()) {
      const QString value = attribute.value().toString().trimmed();
      if (attribute.name() == u"base") return false;
      if (attribute.name() == u"href" || attribute.name() == u"src") {
        if (!value.startsWith('#')) return false;
      }
      if (value.contains("url", Qt::CaseInsensitive) &&
          !localReference.match(value).hasMatch())
        return false;
    }
  }
  return !xml.hasError();
}

QImage decodeImage(QByteArray contents, QString extension) {
  if (contents.isEmpty() || contents.size() > kMaxBytes) return {};
  if (extension == "svg") {
    if (!safeSvg(contents)) return {};
    QSvgRenderer renderer(contents);
    const QSize size = renderer.defaultSize();
    if (!renderer.isValid() || !validSize(size)) return {};
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    return image;
  }

  QBuffer buffer(&contents);
  buffer.open(QIODevice::ReadOnly);
  QImageReader reader(&buffer, extension.toLatin1());
  reader.setAutoDetectImageFormat(false);
  reader.setAutoTransform(true);
  if (!validSize(reader.size())) return {};
  return reader.read();
}

QByteArray readContents(QString path) {
  QFile file(path);
  const QFileInfo info(file);
  if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly))
    return {};
  return file.read(kMaxBytes + 1);
}

QString escapeMarkdown(QString text) {
  text.replace('\n', ' ');
  text.replace('\r', ' ');
  text.replace('\\', "\\\\");
  text.replace('[', "\\[");
  text.replace(']', "\\]");
  text.replace('*', "\\*");
  text.replace('_', "\\_");
  text.replace('&', "&amp;");
  text.replace('`', "\\`");
  text.replace('<', "&lt;");
  text.replace('>', "&gt;");
  return text;
}

QString codeMarkdown(const CodeBlock& block) {
  QString fence = "```";
  while (block.code.contains(fence)) fence += '`';
  QString language = block.language.simplified();
  language.remove(QRegularExpression("[^a-zA-Z0-9_+#-]"));
  return fence + language + '\n' + block.code +
         (block.code.endsWith('\n') ? "" : "\n") + fence;
}

QString prefixLines(const QString& text, const QString& prefix) {
  QStringList lines = text.split('\n');
  for (QString& line : lines) line.prepend(prefix);
  return lines.join('\n');
}

QString blockMarkdown(const Block& block) {
  switch (block.kind()) {
    case Kind::Group: {
      const auto& group = static_cast<const CompositeBlock&>(block);
      QStringList children;
      if (!group.title.isEmpty())
        children << "**" + escapeMarkdown(group.title) + "**";
      for (const auto& child : group.children)
        children << blockMarkdown(*child);
      return prefixLines(children.join("\n\n"), "> ");
    }
    case Kind::Text:
      return static_cast<const TextBlock&>(block).markdown;
    case Kind::Code:
      return codeMarkdown(static_cast<const CodeBlock&>(block));
    case Kind::Task:
    case Kind::Image:
      break;
  }
  return {};
}

bool validFileName(const QString& name) {
  static const QRegularExpression pattern(
      R"(^[a-zA-Z0-9_-][a-zA-Z0-9_.-]{0,254}\z)");
  return pattern.match(name).hasMatch() && !name.endsWith('.');
}

QString uniqueName(QString extension) {
  const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  const QString name = id + '.' + extension;
  return extension.isEmpty() || !validFileName(name) ? id : name;
}

// Внешние ресурсы Markdown не требуются для автономного экспорта.
class ExportDocument : public QTextDocument {
 protected:
  QVariant loadResource(int, const QUrl&) override {
    return {};
  }
};

struct AttachmentLink {
  int begin;
  int end;
  QString url;
};

QVector<AttachmentLink> attachmentLinks(const QTextDocument& document) {
  QVector<AttachmentLink> links;
  for (QTextBlock block = document.begin(); block.isValid();
       block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      const QString url = fragment.charFormat().anchorHref();
      if (!url.startsWith("yan:")) continue;
      const int end = fragment.position() + fragment.length();
      if (!links.isEmpty() && links.back().end == fragment.position() &&
          links.back().url == url) {
        links.back().end = end;
      } else {
        links.append({fragment.position(), end, url});
      }
    }
  }
  return links;
}

bool writePdf(QSaveFile& output, QTextDocument& document) {
  {
    QPdfWriter writer(&output);
    writer.setResolution(96);
    document.print(&writer);
  }
  return output.pos() > 0;
}
}  // namespace

QString Attachment::url() const {
  const QJsonObject object{{"file", fileName},
                           {"name", name},
                           {"caption", caption},
                           {"width", width},
                           {"image", image}};
  const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
  return "yan:" +
         QString::fromLatin1(json.toBase64(QByteArray::Base64UrlEncoding |
                                           QByteArray::OmitTrailingEquals));
}

Attachment Attachment::fromUrl(QString url) {
  if (!url.startsWith("yan:")) return {};
  const auto decoded = QByteArray::fromBase64Encoding(
      url.mid(4).toLatin1(),
      QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
  if (!decoded) return {};
  const QJsonObject object = QJsonDocument::fromJson(decoded.decoded).object();
  const QString fileName = object.value("file").toString();
  if (!validFileName(fileName)) return {};
  const QString name = object.value("name").toString(fileName);
  return {fileName, name.isEmpty() ? fileName : name,
          object.value("caption").toString(),
          qMax(1, object.value("width").toInt(560)),
          object.value("image").toBool() &&
              supported(QFileInfo(fileName).suffix().toLower())};
}

QString legacyTaskMarkdown(QString markdown, bool checked) {
  markdown = markdown.trimmed();
  // Неразрывный пробел сохраняет маркер пустого пункта при чтении Qt.
  if (markdown.isEmpty()) markdown = QChar::Nbsp;
  return QString(checked ? "- [x] " : "- [ ] ") +
         prefixLines(markdown, "  ").mid(2);
}

QString legacyImageMarkdown(QString fileName, QString caption, int width) {
  const Attachment attachment{fileName, fileName, caption, width, true};
  const QString label =
      caption.isEmpty() ? fileName : caption + " · " + fileName;
  return '[' + escapeMarkdown(label) + "](" + attachment.url() + ')';
}

QString importImage(const QMimeData& data, QString folder, QString& error) {
  error.clear();
  if (QFileInfo(folder).isSymLink()) {
    error = "Некорректная папка вложений.";
    return {};
  }
  QByteArray contents;
  QString extension;
  if (!data.urls().isEmpty()) {
    const QUrl url = data.urls().first();
    const QString path = url.toLocalFile();
    extension = QFileInfo(path).suffix().toLower();
    if (supported(extension)) contents = readContents(path);
  } else if (data.hasImage()) {
    const QImage image = qvariant_cast<QImage>(data.imageData());
    extension = "png";
    QBuffer buffer(&contents);
    buffer.open(QIODevice::WriteOnly);
    if (!validSize(image.size()) || !image.save(&buffer, "PNG"))
      contents.clear();
  } else {
    for (const QString& format : {"image/png", "image/jpeg", "image/webp",
                                  "image/gif", "image/svg+xml"}) {
      if (!data.hasFormat(format)) continue;
      extension = format.section('/', 1).section('+', 0, 0);
      contents = data.data(format);
      break;
    }
  }

  if (!supported(extension) || decodeImage(contents, extension).isNull()) {
    error = "Не удалось прочитать изображение или превышен допустимый размер.";
    return {};
  }
  const QString name =
      QUuid::createUuid().toString(QUuid::WithoutBraces) + '.' + extension;
  QFile file(QDir(folder).filePath(name));
  if (!QDir().mkpath(folder) ||
      !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
    error = "Не удалось создать файл изображения.";
    return {};
  }
  if (file.write(contents) != contents.size() || !file.flush()) {
    file.remove();
    error = "Не удалось сохранить изображение.";
    return {};
  }
  return name;
}

Attachment importAttachment(const QMimeData& data, QString folder,
                            QString& error) {
  error.clear();
  if (QFileInfo(folder).isSymLink()) {
    error = "Некорректная папка вложений.";
    return {};
  }
  if (data.urls().isEmpty()) {
    const QString fileName = importImage(data, folder, error);
    if (fileName.isEmpty()) return {};
    return {
        fileName, "Изображение." + QFileInfo(fileName).suffix(), {}, 560, true};
  }

  const QFileInfo source(data.urls().first().toLocalFile());
  if (!source.isFile() || source.isSymLink()) {
    error = "Выберите обычный локальный файл.";
    return {};
  }
  QFile input(source.filePath());
  if (!input.open(QIODevice::ReadOnly)) {
    error = "Не удалось открыть файл вложения.";
    return {};
  }
  const QByteArray contents = input.read(kMaxBytes + 1);
  if (input.error() != QFileDevice::NoError || contents.size() > kMaxBytes) {
    error = "Не удалось прочитать файл или превышен допустимый размер.";
    return {};
  }

  const QString extension = source.suffix().toLower();
  const QString fileName = uniqueName(extension);
  QFile output(QDir(folder).filePath(fileName));
  if (!QDir().mkpath(folder) ||
      !output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
    error = "Не удалось создать файл вложения.";
    return {};
  }
  if (output.write(contents) != contents.size() || !output.flush()) {
    output.remove();
    error = "Не удалось сохранить вложение.";
    return {};
  }
  const bool image =
      supported(extension) && !decodeImage(contents, extension).isNull();
  return {fileName, source.fileName(), {}, 560, image};
}

QImage readImage(QString path) {
  const QString extension = QFileInfo(path).suffix().toLower();
  if (!supported(extension)) return {};
  return decodeImage(readContents(path), extension);
}

bool exportNote(const Note& note, QString folder, QString destination,
                QString& error) {
  error.clear();
  const QFileInfo target(destination);
  const QString extension = target.suffix().toLower();
  if (extension != "md" && extension != "pdf") {
    error = "Выберите файл с расширением .md или .pdf.";
    return false;
  }
  const bool pdf = extension == "pdf";
  QStringList blocks;
  if (!note.root.title.isEmpty())
    blocks << "# " + escapeMarkdown(note.root.title);
  if (!note.root.tags.isEmpty()) blocks << escapeMarkdown(note.root.tags);
  for (const auto& block : note.root.children) blocks << blockMarkdown(*block);
  QString markdown = blocks.join("\n\n") + '\n';

  ExportDocument document;
  document.setMarkdown(markdown);
  const auto links = attachmentLinks(document);
  std::unique_ptr<QTemporaryDir> exported;
  QHash<QString, QString> paths;
  QHash<QString, QString> labels;
  // Qt пропускает экранирование закрывающих скобок в подписях ссылок.
  const QString labelPrefix =
      "B" + QUuid::createUuid().toString(QUuid::Id128).left(8);
  const auto exportLabel = [&](const QString& text) {
    if (pdf) return text;
    const QString label = labelPrefix + QString::number(labels.size()) + "END";
    labels.insert(label, escapeMarkdown(text));
    return label;
  };
  for (auto it = links.crbegin(); it != links.crend(); ++it) {
    const Attachment attachment = Attachment::fromUrl(it->url);
    QTextCursor cursor(&document);
    cursor.setPosition(it->begin);
    cursor.setPosition(it->end, QTextCursor::KeepAnchor);

    const QFileInfo source(QDir(folder).filePath(attachment.fileName));
    if (attachment.fileName.isEmpty() || QFileInfo(folder).isSymLink() ||
        source.isSymLink() || !source.isFile()) {
      const QString label =
          attachment.name.isEmpty() ? cursor.selectedText() : attachment.name;
      error = "Вложение недоступно: " + label;
      return false;
    }

    QString path;
    if (!pdf) {
      if (!exported)
        exported = std::make_unique<QTemporaryDir>(
            target.dir().filePath("attachments-XXXXXX"));
      if (!exported->isValid()) {
        error = "Не удалось создать папку для вложений.";
        return false;
      }
      if (!paths.contains(attachment.fileName)) {
        if (!QFile::copy(
                source.filePath(),
                QDir(exported->path()).filePath(attachment.fileName))) {
          error = "Не удалось скопировать вложение.";
          return false;
        }
        paths.insert(
            attachment.fileName,
            QFileInfo(exported->path()).fileName() + '/' + attachment.fileName);
      }
      path = paths.value(attachment.fileName);
    } else if (attachment.image) {
      QImage image = readImage(source.filePath());
      if (image.isNull()) {
        error = "Изображение недоступно: " + attachment.name;
        return false;
      }
      const QSize limit(qBound(1, attachment.width, 560), 700);
      if (image.width() > limit.width() || image.height() > limit.height())
        image =
            image.scaled(limit, Qt::KeepAspectRatio, Qt::SmoothTransformation);
      path = "blocknote-attachment:" + QString::number(it->begin);
      document.addResource(QTextDocument::ImageResource, QUrl(path), image);
    }

    if (attachment.image) {
      QTextImageFormat format;
      format.setName(path);
      const QString caption =
          attachment.caption.isEmpty() ? attachment.name : attachment.caption;
      format.setProperty(QTextFormat::ImageAltText, exportLabel(caption));
      cursor.insertImage(format);
      if (!attachment.caption.isEmpty())
        cursor.insertText(" " + exportLabel(attachment.caption),
                          QTextCharFormat());
    } else {
      QTextCharFormat format;
      if (!pdf) {
        format.setAnchor(true);
        format.setAnchorHref(path);
      }
      cursor.insertText(exportLabel(attachment.name), format);
    }
  }
  if (!pdf && !links.isEmpty()) {
    markdown = document.toMarkdown();
    for (auto it = labels.cbegin(); it != labels.cend(); ++it)
      markdown.replace(it.key(), it.value());
  }

  QSaveFile output(destination);
  if (!output.open(QIODevice::WriteOnly)) {
    error = "Не удалось открыть файл для экспорта.";
    return false;
  }
  const QByteArray utf8 = markdown.toUtf8();
  const bool written =
      pdf ? writePdf(output, document) : output.write(utf8) == utf8.size();
  if (!written || !output.commit()) {
    error = "Не удалось сохранить экспорт.";
    return false;
  }
  if (exported) exported->setAutoRemove(false);
  return true;
}
}  // namespace blocknote
namespace blocknote {
QString Attachment::label() const {
  return escapeMarkdown(caption.isEmpty() ? name : caption + " · " + name);
}
}  // namespace blocknote
