#include "blocknote/NotesEditor.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextList>
#include <QToolButton>
#include <QtMath>

#include "blocknote/Icons.hpp"

namespace blocknote {
namespace {

// Подсветка меняет только отображение, исходник остаётся обычным текстом.
class EditorHighlighter final : public QSyntaxHighlighter {
 public:
  EditorHighlighter(QTextDocument* document, const Block& block)
      : QSyntaxHighlighter(document), code_(block.kind() == Kind::Code) {
    setObjectName("blocknoteHighlighter");
    if (code_) setLanguage(static_cast<const CodeBlock&>(block).language);
  }

  void setLanguage(const QString& language) {
    const bool python = language.startsWith("Py", Qt::CaseInsensitive);
    const QString words =
        python
            ? "and|as|assert|async|await|break|class|continue|def|del|elif|"
              "else|"
              "except|False|finally|for|from|if|import|in|is|lambda|None|not|"
              "or|"
              "pass|raise|return|True|try|while|with|yield"
            : "auto|bool|break|case|catch|char|class|const|continue|default|"
              "delete|do|double|else|enum|explicit|false|float|for|if|int|long|"
              "namespace|new|nullptr|override|private|protected|public|return|"
              "static|struct|switch|template|throw|true|try|using|virtual|void|"
              "while";
    pattern_.setPattern(
        QString(
            R"rx(("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')|(%1)|\b(%2)\b|\b(\d+(?:\.\d+)?)\b)rx")
            .arg(python ? "#.*" : "//.*", words));
    rehighlight();
  }

 protected:
  void highlightBlock(const QString& text) override {
    const bool dark = qApp->property("dark").toBool();
    if (!code_) {
      const auto block = currentBlock();
      for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto part = it.fragment();
        const auto chars = part.charFormat();
        QTextCharFormat display = chars;
        if (chars.fontFixedPitch())
          display.setBackground(QColor(dark ? "#394a61" : "#e2ecf8"));
        if (chars.isAnchor())
          display.setForeground(QColor(dark ? "#92c5ff" : "#1858ad"));
        if (chars.fontFixedPitch() || chars.isAnchor())
          setFormat(part.position() - block.position(), part.length(), display);
      }
      return;
    }
    const QColor colors[] = {QColor(dark ? "#74dfc6" : "#116857"),
                             QColor(dark ? "#acbcd0" : "#526579"),
                             QColor(dark ? "#99c6ff" : "#2255aa"),
                             QColor(dark ? "#ffbe8a" : "#9b4d1e")};
    auto matches = pattern_.globalMatch(text);
    while (matches.hasNext()) {
      const auto match = matches.next();
      setFormat(match.capturedStart(), match.capturedLength(),
                colors[match.lastCapturedIndex() - 1]);
    }
  }

 private:
  bool code_;
  QRegularExpression pattern_;
};

const QStringList kParagraphs = {"Текст",       "Заголовок 1", "Заголовок 2",
                                 "Заголовок 3", "Список",      "Нумерация",
                                 "Цитата"};

bool containsAttachment(const QMimeData* data) {
  if (data->hasImage() || data->hasFormat("image/svg+xml")) return true;
  for (const auto& url : data->urls()) {
    if (url.isLocalFile()) return true;
  }
  return false;
}

}  // namespace

NotesEditor::NotesEditor(const Block& block, QWidget* parent, QString folder)
    : QTextEdit(parent), id_(block.id), code_(block.kind() == Kind::Code) {
  attachmentFolder_ = folder;
  setFrameShape(QFrame::NoFrame);
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setStyleSheet(
      code_
          ? "QTextEdit {border:none;padding:0;background:transparent;font:15px "
            "'Menlo';}"
          : "QTextEdit "
            "{border:none;padding:0;background:transparent;font-size:17px;}");
  document()->setDocumentMargin(4);
  QFont body =
      code_ ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : font();
  body.setPixelSize(code_ ? 15 : 17);
  setFont(body);
  setTabStopDistance(fontMetrics().horizontalAdvance(' ') * 4);
  setAcceptRichText(!code_);
  if (code_) {
    const auto& source = static_cast<const CodeBlock&>(block);
    setPlaceholderText("Введите код");
    setPlainText(source.code);
  } else if (block.kind() == Kind::Text) {
    setPlaceholderText("Начните писать…");
    setupAttachments(static_cast<const TextBlock&>(block).markdown);
  }

  new EditorHighlighter(document(), block);
  connect(document()->documentLayout(),
          &QAbstractTextDocumentLayout::documentSizeChanged, this,
          &NotesEditor::fit);
  fit();
  // Повторная подсветка тоже может вызвать textChanged.
  connect(
      this, &QTextEdit::textChanged, this,
      [this, previous = code_ ? toPlainText() : contentMarkdown()]() mutable {
        const QString content = code_ ? toPlainText() : contentMarkdown();
        if (content == previous) return;
        previous = content;
        emit edited(id_, content);
      });
}

void NotesEditor::setLanguage(QString language) {
  if (!code_) return;
  auto* highlighter =
      document()->findChild<QSyntaxHighlighter*>("blocknoteHighlighter");
  if (highlighter)
    static_cast<EditorHighlighter*>(highlighter)->setLanguage(language);
}

void NotesEditor::fit() {
  setFixedHeight(qMax(36, qCeil(document()->size().height()) + 4));
}

void NotesEditor::highlightMatches(QString query) {
  QList<QTextEdit::ExtraSelection> selections;
  const bool dark = qApp->property("dark").toBool();
  const auto terms =
      query.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
  for (const auto& term : terms) {
    if (term.startsWith('#')) continue;
    auto match = document()->find(term);
    while (!match.isNull()) {
      QTextEdit::ExtraSelection selection;
      selection.cursor = match;
      selection.format.setBackground(QColor(dark ? "#71582a" : "#ffdc87"));
      selections.append(selection);
      match = document()->find(term, match);
    }
  }
  setExtraSelections(selections);
}

void NotesEditor::paintEvent(QPaintEvent* event) {
  if (!code_) {
    QPainter painter(viewport());
    painter.setClipRegion(event->region());
    painter.translate(-horizontalScrollBar()->value(),
                      -verticalScrollBar()->value());
    const bool dark = qApp->property("dark").toBool();
    for (auto block = document()->begin(); block.isValid();
         block = block.next()) {
      const auto format = block.blockFormat();
      if (!format.intProperty(QTextFormat::BlockQuoteLevel)) continue;
      const auto rect = document()->documentLayout()->blockBoundingRect(block);
      const QRectF background(format.leftMargin() - 12, rect.top(),
                              rect.right() - format.leftMargin() + 12,
                              rect.height());
      painter.fillRect(background, QColor(dark ? "#263546" : "#edf3fb"));
      painter.fillRect(QRectF(background.topLeft(), QSizeF(3, rect.height())),
                       QColor(dark ? "#829bb7" : "#738fac"));
    }
  }
  QTextEdit::paintEvent(event);
}

bool NotesEditor::canInsertFromMimeData(const QMimeData* data) const {
  if (code_) return data->hasText();
  return containsAttachment(data) || QTextEdit::canInsertFromMimeData(data);
}

void NotesEditor::insertFromMimeData(const QMimeData* data) {
  if (code_) {
    if (data->hasText()) insertPlainText(data->text());
    return;
  }
  if (containsAttachment(data)) {
    insertAttachment(data);
    return;
  }
  QTextEdit::insertFromMimeData(data);
}

void NotesEditor::focusInEvent(QFocusEvent* event) {
  QTextEdit::focusInEvent(event);
  emit activated();
  if (!toolbarHost_) return;
  if (code_)
    emit toolbarRequested(false);
  else
    showStyles();
}

void NotesEditor::mouseReleaseEvent(QMouseEvent* event) {
  QTextEdit::mouseReleaseEvent(event);
  if (code_ || event->button() != Qt::LeftButton) return;
  const QPoint point = event->position().toPoint();
  if (!textCursor().hasSelection() && clickAttachment(point)) return;
  const QString link = anchorAt(point);
  if (!textCursor().hasSelection() && link.startsWith("blocknote://")) {
    bool ok = false;
    const Id target = link.mid(12).toLongLong(&ok);
    if (ok && target > 0) {
      emit follow(target);
      return;
    }
  }
  showStyles();
}

void NotesEditor::keyPressEvent(QKeyEvent* event) {
  if (!code_ && event->text() == "/" && textCursor().block().text().isEmpty() &&
      !textCursor().hasSelection()) {
    event->accept();
    emit slashRequested();
    return;
  }
  if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
      (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
    emit insertBelow();
    return;
  }
  if (!code_ && event->matches(QKeySequence::Bold)) {
    format("Полужирный");
    return;
  }
  if (!code_ && event->matches(QKeySequence::Italic)) {
    format("Курсив");
    return;
  }
  if (event->key() == Qt::Key_Escape && toolbarHost_ &&
      toolbarHost_->isVisible()) {
    emit toolbarRequested(false);
    return;
  }
  QTextEdit::keyPressEvent(event);
}

void NotesEditor::contextMenuEvent(QContextMenuEvent* event) {
  auto* menu = createStandardContextMenu();
  styleMenu(menu);
  menu->setAttribute(Qt::WA_DeleteOnClose);
  if (!code_) {
    menu->addSeparator();
    menu->addAction("Форматирование", this, &NotesEditor::showStyles);
    menu->addAction("Ссылка на заметку…", this, &NotesEditor::linkRequested);
  }
  menu->addAction("Добавить блок ниже", this, &NotesEditor::insertBelow);
  menu->popup(event->globalPos());
}

void NotesEditor::showStyles() {
  QWidget* host = toolbarHost_;
  if (code_ || !host || !host->layout()) return;
  if (auto* old = host->findChild<QFrame*>("blocknoteStyles")) {
    if (old->property("editorId").toLongLong() == id_) {
      emit toolbarRequested(true);
      return;
    }
    old->setObjectName({});
    host->layout()->removeWidget(old);
    old->hide();
    old->deleteLater();
  }
  auto* bar = new QFrame(host);
  bar->setObjectName("blocknoteStyles");
  bar->setProperty("editorId", id_);
  auto* layout = new QVBoxLayout(bar);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(4);
  const bool narrow = window()->width() < 410;
  auto addRow = [bar, layout] {
    auto* row = new QWidget(bar);
    auto* grid = new QGridLayout(row);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(3);
    layout->addWidget(row);
    return grid;
  };
  auto* main = addRow();
  auto* extra = addRow();
  auto button = [narrow](QGridLayout* row, QString name, QString hint) {
    auto* item = new QToolButton(row->parentWidget());
    item->setObjectName(name);
    item->setAccessibleName(hint);
    item->setToolTip(hint);
    item->setFocusPolicy(Qt::NoFocus);
    item->setCursor(Qt::PointingHandCursor);
    item->setIconSize(QSize(18, 18));
    item->setFixedSize(34, 34);
    const int columns = narrow ? 4 : 7;
    const int index = row->count();
    row->addWidget(item, index / columns, index % columns, Qt::AlignCenter);
    return item;
  };
  auto* type = button(main, "paragraph", "Стиль абзаца");
  type->setFixedWidth(narrow ? 80 : 118);
  type->setProperty("lucide", "chevron-down");
  type->setIcon(lucide("chevron-down"));
  type->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  type->setLayoutDirection(Qt::RightToLeft);
  auto* menu = new QMenu(type);
  styleMenu(menu);
  type->setMenu(menu);
  type->setPopupMode(QToolButton::InstantPopup);
  for (const auto& style : kParagraphs) {
    menu->addAction(style, this, [this, bar, style] {
      if (bar->isVisible()) format(style);
    });
  }

  const QList<QPair<QString, QString>> actions = {
      {"bold", "Полужирный"},
      {"italic", "Курсив"},
      {"strikethrough", "Зачёркнутый"},
      {"code", "Код"},
      {"link", "Ссылка на заметку"},
      {"heading-1", "Заголовок 1"},
      {"heading-2", "Заголовок 2"},
      {"heading-3", "Заголовок 3"},
      {"list", "Список"},
      {"list-ordered", "Нумерация"},
      {"square-check", "Список задач"},
      {"paperclip", "Прикрепить файл"},
      {"quote", "Цитата"},
      {"remove-formatting", "Отменить форматирование"}};
  for (const auto& [name, hint] : actions) {
    const bool paragraph = kParagraphs.contains(hint);
    auto* row = paragraph || name == "remove-formatting" ||
                        name == "square-check" || name == "paperclip"
                    ? extra
                    : main;
    auto* item = button(row, name, hint);
    item->setProperty("lucide", name);
    item->setIcon(lucide(name));
    if (name == "remove-formatting") {
      item->setText(hint);
      item->setToolButtonStyle(Qt::ToolButtonTextOnly);
      item->setFixedWidth(item->fontMetrics().horizontalAdvance(hint) + 30);
    }
    item->setCheckable(name != "remove-formatting" && name != "link" &&
                       name != "paperclip");
    connect(item, &QToolButton::clicked, this,
            [this, bar, name, hint, paragraph](bool checked) {
              if (!bar->isVisible()) return;
              if (name == "link") {
                emit linkRequested();
              } else if (name == "paperclip") {
                insertAttachment();
              } else if (name == "square-check") {
                toggleChecklist();
              } else {
                format(paragraph && !checked ? "Текст" : hint);
              }
            });
  }
  auto* expand = button(main, "expand", "Раскрыть панель");
  expand->setCheckable(true);
  const QString settings = window()->property("settingsPath").toString();
  if (!settings.isEmpty())
    expand->setChecked(QSettings(settings, QSettings::IniFormat)
                           .value("toolbarExpanded", false)
                           .toBool());
  auto setExpanded = [extra, expand] {
    const bool full = expand->isChecked();
    extra->parentWidget()->setVisible(full);
    const QString arrow = full ? "chevron-up" : "chevron-down";
    expand->setProperty("lucide", arrow);
    expand->setIcon(lucide(arrow));
    expand->setToolTip(full ? "Свернуть панель" : "Раскрыть панель");
    expand->setAccessibleName(expand->toolTip());
  };
  connect(expand, &QToolButton::clicked, bar,
          [this, settings, setExpanded](bool full) {
            if (!settings.isEmpty())
              QSettings(settings, QSettings::IniFormat)
                  .setValue("toolbarExpanded", full);
            setExpanded();
            emit toolbarRequested(true);
          });
  auto refresh = [this, type, bar] {
    if (bar->objectName().isEmpty()) return;
    const auto cursor = textCursor();
    const auto block = cursor.blockFormat();
    QString style = "Текст";
    if (block.headingLevel())
      style = "Заголовок " + QString::number(block.headingLevel());
    else if (block.marker() != QTextBlockFormat::MarkerType::NoMarker)
      style = "Список задач";
    else if (auto* list = cursor.currentList())
      style = list->format().style() == QTextListFormat::ListDecimal
                  ? "Нумерация"
                  : "Список";
    else if (block.intProperty(QTextFormat::BlockQuoteLevel))
      style = "Цитата";
    type->setText(QString(style).replace("Заголовок ", "H"));
    for (auto* item : bar->findChildren<QToolButton*>()) {
      const QString name = item->objectName();
      if (name == "bold")
        item->setChecked(fontWeight() >= QFont::Bold);
      else if (name == "italic")
        item->setChecked(fontItalic());
      else if (name == "strikethrough")
        item->setChecked(currentCharFormat().fontStrikeOut());
      else if (name == "code")
        item->setChecked(currentCharFormat().fontFixedPitch());
      else if (name != "expand")
        item->setChecked(item->toolTip() == style);
    }
  };
  connect(this, &QTextEdit::currentCharFormatChanged, bar, refresh);
  connect(this, &QTextEdit::cursorPositionChanged, bar, refresh);
  connect(this, &QTextEdit::textChanged, bar, refresh);
  connect(this, &QObject::destroyed, bar, [host, bar] {
    if (bar->objectName().isEmpty()) return;
    bar->setObjectName({});
    host->layout()->removeWidget(bar);
    host->hide();
    bar->deleteLater();
  });
  host->layout()->addWidget(bar);
  setExpanded();
  refresh();
  bar->show();
  emit toolbarRequested(true);
}

void NotesEditor::toggleChecklist() {
  if (code_ || isReadOnly()) return;
  setFocus();
  using Marker = QTextBlockFormat::MarkerType;
  QTextCursor edit = textCursor();
  const int start = edit.selectionStart();
  const int last = qMax(start, edit.selectionEnd() - 1);
  const auto first = document()->findBlock(start);
  bool remove = true;
  for (auto block = first; block.isValid() && block.position() <= last;
       block = block.next()) {
    if (block.blockFormat().marker() == Marker::NoMarker) {
      remove = false;
      break;
    }
  }

  edit.beginEditBlock();
  QTextList* checklist = nullptr;
  QTextListFormat listFormat;
  listFormat.setStyle(QTextListFormat::ListDisc);
  listFormat.setIndent(1);
  for (auto block = first; block.isValid() && block.position() <= last;
       block = block.next()) {
    QTextCursor line(block);
    const auto marker = block.blockFormat().marker();
    QTextBlockFormat paragraph;
    if (!remove)
      paragraph.setMarker(marker == Marker::NoMarker ? Marker::Unchecked
                                                     : marker);
    line.setBlockFormat(paragraph);
    if (!remove) {
      if (checklist)
        checklist->add(block);
      else
        checklist = line.createList(listFormat);
    }
  }
  edit.endEditBlock();
}

void NotesEditor::format(QString style) {
  setFocus();
  QTextCursor cursor = textCursor();
  if (style == "Отменить форматирование") {
    if (!cursor.hasSelection()) {
      setCurrentCharFormat({});
      return;
    }
    const auto start = cursor.selectionStart();
    cursor.beginEditBlock();
    for (int pos = cursor.selectionEnd(); pos > start; --pos) {
      cursor.setPosition(pos);
      cursor.movePosition(QTextCursor::PreviousCharacter,
                          QTextCursor::KeepAnchor);
      auto f = cursor.charFormat();
      if (!f.isImageFormat() && !f.isAnchor()) cursor.setCharFormat({});
      pos = cursor.selectionStart() + 1;
    }
    cursor.endEditBlock();
    return;
  }
  if (style == "Полужирный" || style == "Курсив" || style == "Код" ||
      style == "Зачёркнутый") {
    QTextCharFormat chars;
    if (style == "Полужирный") {
      chars.setFontWeight(fontWeight() >= QFont::Bold ? QFont::Normal
                                                      : QFont::Bold);
    } else if (style == "Зачёркнутый") {
      chars.setFontStrikeOut(!currentCharFormat().fontStrikeOut());
    } else if (style == "Курсив") {
      chars.setFontItalic(!fontItalic());
    } else {
      bool enable = !currentCharFormat().fontFixedPitch();
      chars.setFontFixedPitch(enable);
      chars.setFontFamilies(
          {enable ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family()
                  : font().family()});
    }
    mergeCurrentCharFormat(chars);
    return;
  }
  cursor.beginEditBlock();
  QTextBlockFormat paragraph;
  const int level = style.startsWith("Заголовок") ? style.right(1).toInt() : 0;
  paragraph.setHeadingLevel(level);
  if (style == "Цитата") {
    paragraph.setProperty(QTextFormat::BlockQuoteLevel, 1);
    paragraph.setLeftMargin(22);
  }
  cursor.setBlockFormat(paragraph);
  QTextCursor contents = cursor;
  contents.setPosition(cursor.selectionStart());
  contents.movePosition(QTextCursor::StartOfBlock);
  const int start = contents.position();
  contents.setPosition(
      qMax(cursor.selectionStart(), cursor.selectionEnd() - 1));
  contents.movePosition(QTextCursor::EndOfBlock);
  contents.setPosition(start, QTextCursor::KeepAnchor);
  QTextCharFormat chars;
  chars.setProperty(QTextFormat::FontSizeAdjustment, level ? 4 - level : 0);
  chars.setFontWeight(level ? QFont::Bold : QFont::Normal);
  contents.mergeCharFormat(chars);
  cursor.setBlockCharFormat(chars);
  if (style == "Список" || style == "Нумерация") {
    QTextListFormat list;
    list.setStyle(style == "Список" ? QTextListFormat::ListDisc
                                    : QTextListFormat::ListDecimal);
    list.setIndent(1);
    cursor.createList(list);
  }
  cursor.endEditBlock();
  setTextCursor(cursor);
}

void NotesEditor::insertLink(Id target, QString label) {
  if (code_ || target <= 0) return;
  auto cursor = textCursor();
  QTextCharFormat link;
  link.setAnchor(true);
  link.setAnchorHref(QString("blocknote://%1").arg(target));
  link.setFontUnderline(true);
  cursor.insertText(cursor.hasSelection() ? cursor.selectedText() : label,
                    link);
  setTextCursor(cursor);
  setCurrentCharFormat(QTextCharFormat());
  setFocus();
}

}  // namespace blocknote
