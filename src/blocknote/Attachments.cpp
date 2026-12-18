#include <QtWidgets>

#include "blocknote/Media.hpp"
#include "blocknote/NotesEditor.hpp"
namespace blocknote {
namespace {
QString localPath(QString folder, const Attachment& a) {
  if (folder.isEmpty() || QFileInfo(folder).isSymLink() || a.fileName.isEmpty())
    return {};
  QFileInfo file(QDir(folder), a.fileName);
  return file.isFile() && !file.isSymLink() ? file.absoluteFilePath()
                                            : QString();
}
QTextImageFormat picture(const Attachment& a) {
  QTextImageFormat f;
  f.setName("yan-image:" + a.fileName);
  f.setProperty(QTextFormat::UserProperty, a.url());
  f.setToolTip(a.caption.isEmpty() ? a.name : a.caption);
  f.setWidth(qBound(1, a.width, 1600));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  f.setMaximumWidth(QTextLength(QTextLength::PercentageLength, 100));
#endif
  return f;
}
void put(QTextCursor c, const Attachment& a, QString folder) {
  auto path = localPath(folder, a);
  if (a.image && !path.isEmpty()) {
    auto image = readImage(path);
    if (!image.isNull()) {
      auto f = picture(a);
      c.document()->addResource(QTextDocument::ImageResource, QUrl(f.name()),
                                image);
      c.insertImage(f);
      return;
    }
  }
  QTextCharFormat f;
  f.setAnchor(true);
  f.setAnchorHref(a.url());
  f.setFontUnderline(true);
  f.setForeground(QBrush(QGuiApplication::palette().color(QPalette::Link)));
  bool missing = path.isEmpty() || a.image;
  f.setToolTip(missing ? "Вложение недоступно" : "Показать в Finder");
  c.insertText((missing ? "⚠ " : "") + a.name, f);
}
struct Part {
  int start, length;
  Attachment a;
};
QList<Part> parts(QTextDocument* doc) {
  QList<Part> result;
  for (auto b = doc->begin(); b.isValid(); b = b.next()) {
    for (auto it = b.begin(); !it.atEnd(); ++it) {
      auto fragment = it.fragment();
      auto f = fragment.charFormat();
      auto url = f.isImageFormat() ? f.stringProperty(QTextFormat::UserProperty)
                                   : f.anchorHref();
      if (!url.startsWith("yan:")) continue;
      auto a = Attachment::fromUrl(url);
      if (!a.fileName.isEmpty())
        result.prepend({fragment.position(), fragment.length(), a});
    }
  }
  return result;
}
void selectPart(QTextCursor& c, const Part& p) {
  c.setPosition(p.start);
  c.setPosition(p.start + p.length, QTextCursor::KeepAnchor);
}
}  // namespace
void NotesEditor::setupAttachments(QString markdown) {
  setUndoRedoEnabled(false);
  setMarkdown(markdown);
  QTextCursor c(document());
  for (const auto& p : parts(document())) {
    selectPart(c, p);
    put(c, p.a, attachmentFolder_);
  }
  for (auto b = document()->begin(); b.isValid(); b = b.next()) {
    if (b.blockFormat().marker() != QTextBlockFormat::MarkerType::NoMarker &&
        b.text() == QString(QChar::Nbsp))
      QTextCursor(b).deleteChar();
  }
  moveCursor(QTextCursor::Start);
  setCurrentCharFormat({});
  setUndoRedoEnabled(true);
}
QString NotesEditor::contentMarkdown() const {
  const auto items = parts(document());
  using Marker = QTextBlockFormat::MarkerType;
  if (document()->isEmpty() &&
      document()->begin().blockFormat().marker() != Marker::NoMarker)
    return legacyTaskMarkdown(
        {}, document()->begin().blockFormat().marker() == Marker::Checked);
  bool emptyTask = false;
  for (auto b = document()->begin(); b.isValid(); b = b.next())
    if (b.length() == 1 && b.blockFormat().marker() != Marker::NoMarker)
      emptyTask = true;
  if (items.isEmpty() && !emptyTask) return document()->toMarkdown();
  // Короткая метка предотвращает перенос длинного URL на отдельную строку.
  std::unique_ptr<QTextDocument> copy(document()->clone());
  QTextCursor c(copy.get());
  QString prefix = "YAN";
  while (copy->toPlainText().contains(prefix)) prefix += "X";
  QStringList labels;
  for (const auto& p : items) {
    selectPart(c, p);
    c.insertText(prefix + QString::number(labels.size()) + "Z",
                 QTextCharFormat());
    labels << "[" + p.a.label() + "](" + p.a.url() + ")";
  }
  for (auto b = copy->begin(); b.isValid(); b = b.next())
    if (b.length() == 1 && b.blockFormat().marker() != Marker::NoMarker)
      QTextCursor(b).insertText(QString(QChar::Nbsp));
  QString md = copy->toMarkdown();
  for (int i = 0; i < labels.size(); ++i)
    md.replace(prefix + QString::number(i) + "Z", labels[i]);
  return md;
}
void NotesEditor::insertAttachment(const QMimeData* data) {
  if (code_ || isReadOnly() || attachmentFolder_.isEmpty()) return;
  QMimeData files;
  if (!data) {
    QList<QUrl> urls;
    for (auto path : QFileDialog::getOpenFileNames(this, "Прикрепить файлы"))
      urls << QUrl::fromLocalFile(path);
    if (urls.empty()) return;
    files.setUrls(urls);
    data = &files;
  }
  auto urls = data->urls();
  if (urls.size() > 1) {
    for (auto url : urls) {
      QMimeData single;
      single.setUrls({url});
      insertAttachment(&single);
    }
    return;
  }
  QString error;
  auto a = importAttachment(*data, attachmentFolder_, error);
  if (a.fileName.isEmpty()) {
    QMessageBox::warning(this, "Вложение", error);
    return;
  }
  auto c = textCursor();
  c.beginEditBlock();
  put(c, a, attachmentFolder_);
  c.endEditBlock();
  setTextCursor(c);
  setCurrentCharFormat({});
  setFocus();
  fit();
}
bool NotesEditor::clickAttachment(QPoint point) {
  auto pos = document()->documentLayout()->hitTest(
      point +
          QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value()),
      Qt::ExactHit);
  for (auto p : parts(document())) {
    if (pos < p.start || pos >= p.start + p.length) continue;
    auto path = localPath(attachmentFolder_, p.a);
    if (path.isEmpty()) {
      QToolTip::showText(viewport()->mapToGlobal(point), "Вложение недоступно");
      return true;
    }
    if (!p.a.image) {
#ifdef Q_OS_MACOS
      QProcess::startDetached("/usr/bin/open", {"-R", path});
#else
      QDesktopServices::openUrl(QUrl::fromLocalFile(attachmentFolder_));
#endif
      return true;
    }
    auto image = readImage(path);
    if (image.isNull()) return true;
    emit toolbarRequested(false);
    QTextCursor c(document());
    selectPart(c, p);
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    auto* row = new QHBoxLayout(popup);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(80, 1600);
    slider->setValue(p.a.width);
    slider->setFixedWidth(180);
    slider->setAccessibleName("Ширина изображения");
    auto* size = new QLabel(QString::number(p.a.width) + " px");
    auto* caption = new QPushButton("Подпись");
    auto* view = new QPushButton("Открыть");
    row->addWidget(slider);
    row->addWidget(size);
    row->addWidget(caption);
    row->addWidget(view);
    connect(slider, &QSlider::valueChanged, popup,
            [this, c, p, size](int value) mutable {
              p.a.width = value;
              c.setCharFormat(picture(p.a));
              size->setText(QString::number(value) + " px");
              fit();
            });
    connect(caption, &QPushButton::clicked, popup,
            [this, c, p, slider, popup]() mutable {
              p.a.width = slider->value();
              popup->hide();
              bool ok = false;
              auto text =
                  QInputDialog::getText(this, "Изображение", "Подпись",
                                        QLineEdit::Normal, p.a.caption, &ok);
              if (ok) {
                p.a.caption = text;
                c.setCharFormat(picture(p.a));
              }
              popup->close();
            });
    connect(view, &QPushButton::clicked, popup, [this, image, popup, path] {
      popup->close();
      auto* area = new QScrollArea(this);
      area->setWindowFlag(Qt::Window);
      area->setAttribute(Qt::WA_DeleteOnClose);
      auto* label = new QLabel;
      label->setPixmap(QPixmap::fromImage(image));
      if (path.endsWith(".gif", Qt::CaseInsensitive)) {
        auto* movie = new QMovie(path, {}, label);
        label->setMovie(movie);
        movie->start();
      }
      area->setWidget(label);
      area->resize(image.size().boundedTo(window()->size()) + QSize(4, 4));
      area->show();
    });
    c.setPosition(p.start);
    auto top = viewport()->mapToGlobal(cursorRect(c).topLeft());
    popup->adjustSize();
    auto bounds = screen()->availableGeometry();
    popup->move(qBound(bounds.left(), top.x(), bounds.right() - popup->width()),
                qMax(bounds.top(), top.y() - popup->height() - 6));
    popup->show();
    return true;
  }
  return false;
}
}  // namespace blocknote
