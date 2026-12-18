#include "mainwindow.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextListFormat>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <QMouseEvent>
#include <QColor>
#include <QFont>
#include <QGraphicsDropShadowEffect>
#include <QDate>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {
const QString primary = QStringLiteral("#6750A4");
const QString surface = QStringLiteral("#FFFFFF");

QPushButton *makeButton(const QString &text, QWidget *parent, bool filled = false) {
    auto *button = new QPushButton(text, parent);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(40);
    button->setProperty("filled", filled);
    button->setStyleSheet(filled
        ? QStringLiteral("QPushButton { background:%1; color:white; border:0; border-radius:20px; padding:0 20px; font-weight:600; } QPushButton:hover { background:#503C8A; }").arg(primary)
        : QStringLiteral("QPushButton { background:#F1EDFA; color:%1; border:0; border-radius:18px; padding:0 16px; font-weight:600; } QPushButton:hover { background:#E7E0F3; }").arg(primary));
    return button;
}
}

NotesEditor::NotesEditor(QWidget *parent) : QTextEdit(parent) {
    setAcceptRichText(true);
    setFrameShape(QFrame::NoFrame);
    setPlaceholderText(QStringLiteral("Напишите что-нибудь или добавьте следующий блок…"));
    setStyleSheet(QStringLiteral("QTextEdit { background:transparent; color:#27252B; selection-background-color:#D7C9F2; font-size:15px; line-height:1.55; padding:8px 4px; }"));
    setMinimumHeight(58);
    setTabChangesFocus(false);
}

void NotesEditor::mousePressEvent(QMouseEvent *event) {
    const QString href = anchorAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && href.startsWith(QStringLiteral("blocknote://"))) {
        bool ok = false;
        const qint64 id = href.mid(QStringLiteral("blocknote://").size()).toLongLong(&ok);
        if (ok) { emit internalLinkActivated(id); return; }
    }
    QTextEdit::mousePressEvent(event);
}

void NotesEditor::mouseReleaseEvent(QMouseEvent *event) {
    QTextEdit::mouseReleaseEvent(event);
    if (event->button() == Qt::LeftButton && textCursor().hasSelection())
        showFormatMenu(mapToGlobal(cursorRect().bottomRight()));
}

void NotesEditor::contextMenuEvent(QContextMenuEvent *event) {
    showFormatMenu(event->globalPos());
}

void NotesEditor::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Return && event->modifiers().testFlag(Qt::ControlModifier)) {
        emit addCellRequested(); return;
    }
    QTextEdit::keyPressEvent(event);
}

void NotesEditor::showFormatMenu(const QPoint &globalPosition) {
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral("QMenu { background:white; border:1px solid #E4E0E8; border-radius:12px; padding:6px; } QMenu::item { padding:8px 18px; border-radius:8px; color:#28252D; } QMenu::item:selected { background:#F1EDFA; color:#6750A4; }"));
    auto *bold = menu.addAction(QStringLiteral("Полужирный"));
    bold->setShortcut(QKeySequence::Bold);
    auto *italic = menu.addAction(QStringLiteral("Курсив"));
    italic->setShortcut(QKeySequence::Italic);
    menu.addSeparator();
    auto *body = menu.addAction(QStringLiteral("Обычный текст"));
    auto *h1 = menu.addAction(QStringLiteral("Заголовок 1"));
    auto *h2 = menu.addAction(QStringLiteral("Заголовок 2"));
    auto *h3 = menu.addAction(QStringLiteral("Заголовок 3"));
    menu.addSeparator();
    auto *bullet = menu.addAction(QStringLiteral("Маркированный список"));
    auto *number = menu.addAction(QStringLiteral("Нумерованный список"));
    auto *quote = menu.addAction(QStringLiteral("Цитата"));
    auto *code = menu.addAction(QStringLiteral("Код"));
    menu.addSeparator();
    auto *link = menu.addAction(QStringLiteral("Ссылка на заметку…"));
    auto *next = menu.addAction(QStringLiteral("Добавить блок ниже  ·  ⌃↵"));
    QAction *picked = menu.exec(globalPosition);
    if (picked == bold) emit styleRequested(QStringLiteral("Полужирный"));
    else if (picked == italic) emit styleRequested(QStringLiteral("Курсив"));
    else if (picked == body) emit styleRequested(QStringLiteral("Обычный текст"));
    else if (picked == h1) emit styleRequested(QStringLiteral("Заголовок 1"));
    else if (picked == h2) emit styleRequested(QStringLiteral("Заголовок 2"));
    else if (picked == h3) emit styleRequested(QStringLiteral("Заголовок 3"));
    else if (picked == bullet) emit styleRequested(QStringLiteral("Маркированный список"));
    else if (picked == number) emit styleRequested(QStringLiteral("Нумерованный список"));
    else if (picked == quote) emit styleRequested(QStringLiteral("Цитата"));
    else if (picked == code) emit styleRequested(QStringLiteral("Код"));
    else if (picked == link) emit linkRequested();
    else if (picked == next) emit addCellRequested();
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Заметки"));
    resize(1160, 800);
    setMinimumSize(800, 600);
    setStyleSheet(QStringLiteral("QMainWindow, QWidget#libraryPage, QWidget#notePage { background:#F7F6FA; color:#29262E; font-family:'SF Pro Display','Helvetica Neue',sans-serif; } QLineEdit { border:1px solid #E5E1E9; background:white; border-radius:14px; padding:11px 14px; font-size:14px; selection-background-color:#D7C9F2; } QLineEdit:focus { border:1px solid #6750A4; } QScrollArea { border:0; background:transparent; }"));

    QString error;
    if (!store_.open(&error)) QMessageBox::critical(this, QStringLiteral("Ошибка хранилища"), error);
    pages_ = new QStackedWidget(this);
    setCentralWidget(pages_);

    // Library: calm Material surface with large title, search, and responsive note tiles.
    libraryPage_ = new QWidget(pages_); libraryPage_->setObjectName(QStringLiteral("libraryPage"));
    auto *libraryRoot = new QVBoxLayout(libraryPage_); libraryRoot->setContentsMargins(64, 44, 64, 48); libraryRoot->setSpacing(24);
    auto *brandRow = new QHBoxLayout;
    auto *brand = new QLabel(QStringLiteral("◈  Блокнот"), libraryPage_); brand->setStyleSheet(QStringLiteral("font-size:15px; font-weight:700; color:#6750A4;"));
    auto *create = makeButton(QStringLiteral("＋  Новая заметка"), libraryPage_, true);
    brandRow->addWidget(brand); brandRow->addStretch(); brandRow->addWidget(create);
    libraryRoot->addLayout(brandRow);
    auto *title = new QLabel(QStringLiteral("Мои заметки"), libraryPage_); title->setStyleSheet(QStringLiteral("font-size:34px; font-weight:700; letter-spacing:-0.4px; color:#29262E;"));
    libraryRoot->addWidget(title);
    auto *subtitle = new QLabel(QStringLiteral("Все идеи и конспекты — в одном месте."), libraryPage_); subtitle->setStyleSheet(QStringLiteral("font-size:14px; color:#79747E;"));
    libraryRoot->addWidget(subtitle);
    search_ = new QLineEdit(libraryPage_); search_->setPlaceholderText(QStringLiteral("⌕   Поиск по заметкам и тегам")); search_->setMinimumHeight(48); search_->setMaximumWidth(620);
    libraryRoot->addWidget(search_);
    auto *scroll = new QScrollArea(libraryPage_); scroll->setWidgetResizable(true);
    auto *gridHost = new QWidget(scroll); tileGrid_ = new QGridLayout(gridHost); tileGrid_->setContentsMargins(4, 4, 12, 12); tileGrid_->setHorizontalSpacing(18); tileGrid_->setVerticalSpacing(18); tileGrid_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scroll->setWidget(gridHost); libraryRoot->addWidget(scroll, 1);
    pages_->addWidget(libraryPage_);

    // Note canvas: notebook cells on a readable centered page.
    notePage_ = new QWidget(pages_); notePage_->setObjectName(QStringLiteral("notePage"));
    auto *noteRoot = new QVBoxLayout(notePage_); noteRoot->setContentsMargins(48, 24, 48, 28); noteRoot->setSpacing(14);
    auto *noteTop = new QHBoxLayout;
    auto *back = new QToolButton(notePage_); back->setText(QStringLiteral("‹  Все заметки")); back->setCursor(Qt::PointingHandCursor); back->setStyleSheet(QStringLiteral("QToolButton { color:#6750A4; font-size:14px; border:0; padding:8px; } QToolButton:hover { background:#EFEAF6; border-radius:12px; }"));
    saveStatus_ = new QLabel(QStringLiteral("Сохранено"), notePage_); saveStatus_->setStyleSheet(QStringLiteral("color:#79747E; font-size:12px;"));
    auto *deleteNote = makeButton(QStringLiteral("Удалить"), notePage_);
    noteTop->addWidget(back); noteTop->addStretch(); noteTop->addWidget(saveStatus_); noteTop->addSpacing(20); noteTop->addWidget(deleteNote);
    noteRoot->addLayout(noteTop);
    noteTitle_ = new QLineEdit(notePage_); noteTitle_->setFrame(false); noteTitle_->setPlaceholderText(QStringLiteral("Без названия")); noteTitle_->setStyleSheet(QStringLiteral("QLineEdit { border:0; background:transparent; font-size:34px; font-weight:700; padding:4px 0; color:#29262E; } QLineEdit:focus { border:0; }"));
    noteRoot->addWidget(noteTitle_);
    noteTags_ = new QLineEdit(notePage_); noteTags_->setPlaceholderText(QStringLiteral("Добавьте теги через запятую")); noteTags_->setMaximumWidth(560); noteRoot->addWidget(noteTags_);
    cellsScroll_ = new QScrollArea(notePage_); cellsScroll_->setWidgetResizable(true); cellsScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *cellsHost = new QWidget(cellsScroll_); cellsLayout_ = new QVBoxLayout(cellsHost); cellsLayout_->setContentsMargins(0, 12, 0, 30); cellsLayout_->setSpacing(0); cellsLayout_->setAlignment(Qt::AlignTop);
    cellsScroll_->setWidget(cellsHost); noteRoot->addWidget(cellsScroll_, 1);
    auto *addBlockButton = makeButton(QStringLiteral("＋  Добавить блок"), notePage_); addBlockButton->setMaximumWidth(190); noteRoot->addWidget(addBlockButton, 0, Qt::AlignLeft);
    pages_->addWidget(notePage_);

    connect(create, &QPushButton::clicked, this, &MainWindow::createNote);
    connect(back, &QToolButton::clicked, this, &MainWindow::returnToLibrary);
    connect(search_, &QLineEdit::textChanged, this, &MainWindow::searchChanged);
    connect(addBlockButton, &QPushButton::clicked, this, [this]{ addCell(); });
    connect(deleteNote, &QPushButton::clicked, this, &MainWindow::deleteCurrentNote);
    connect(noteTitle_, &QLineEdit::textChanged, this, &MainWindow::saveNoteMetadata);
    connect(noteTags_, &QLineEdit::textChanged, this, &MainWindow::saveNoteMetadata);
    rebuildLibrary();
}

QVector<NoteBlock> MainWindow::descendants(qint64 parentId) const {
    QVector<NoteBlock> out;
    for (const auto &block : blocks_) if (block.parentId == parentId) out.push_back(block);
    return out;
}

void MainWindow::rebuildLibrary(const QString &filter) {
    while (QLayoutItem *item = tileGrid_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    QString error;
    blocks_ = store_.all(&error);
    if (!error.isEmpty()) statusBar()->showMessage(error, 5000);
    QVector<NoteBlock> roots;
    const QString needle = filter.trimmed();
    for (const auto &root : blocks_) if (root.parentId == 0) {
        bool matches = needle.isEmpty() || root.title.contains(needle, Qt::CaseInsensitive) || root.tags.contains(needle, Qt::CaseInsensitive);
        for (const auto &child : blocks_) {
            qint64 ancestor = child.parentId;
            while (ancestor && ancestor != root.id) {
                for (const auto &candidate : blocks_) if (candidate.id == ancestor) { ancestor = candidate.parentId; break; }
            }
            if (ancestor == root.id) matches = matches || child.markdown.contains(needle, Qt::CaseInsensitive) || child.tags.contains(needle, Qt::CaseInsensitive) || child.title.contains(needle, Qt::CaseInsensitive);
        }
        if (matches) roots.push_back(root);
    }
    if (roots.isEmpty()) {
        auto *empty = new QFrame(libraryPage_); empty->setStyleSheet(QStringLiteral("QFrame { background:white; border:1px dashed #D6D1DC; border-radius:22px; }"));
        auto *layout = new QVBoxLayout(empty); layout->setContentsMargins(34, 30, 34, 30);
        auto *emptyTitle = new QLabel(filter.isEmpty() ? QStringLiteral("Здесь пока пусто") : QStringLiteral("Ничего не нашлось"), empty); emptyTitle->setStyleSheet(QStringLiteral("font-size:18px; font-weight:600; color:#29262E;"));
        auto *hint = new QLabel(filter.isEmpty() ? QStringLiteral("Создайте первую заметку — она появится здесь плиткой.") : QStringLiteral("Попробуйте другое слово или тег."), empty); hint->setStyleSheet(QStringLiteral("color:#79747E;"));
        layout->addWidget(emptyTitle); layout->addWidget(hint); tileGrid_->addWidget(empty, 0, 0); return;
    }
    int index = 0;
    const QStringList colors = {QStringLiteral("#E9E4F3"), QStringLiteral("#E4EEF5"), QStringLiteral("#F6EBDD"), QStringLiteral("#E6EFE8"), QStringLiteral("#F5E4E8")};
    for (const auto &root : roots) {
        auto *tile = new QFrame(libraryPage_); tile->setCursor(Qt::PointingHandCursor); tile->setFixedSize(272, 190);
        tile->setStyleSheet(QStringLiteral("QFrame { background:white; border:1px solid #EEEAF1; border-radius:20px; } QFrame:hover { border:1px solid #C7B9E2; background:#FEFDFF; }"));
        auto *shadow = new QGraphicsDropShadowEffect(tile); shadow->setBlurRadius(18); shadow->setOffset(0, 5); shadow->setColor(QColor(42, 36, 55, 16)); tile->setGraphicsEffect(shadow);
        auto *layout = new QVBoxLayout(tile); layout->setContentsMargins(18, 16, 18, 16); layout->setSpacing(10);
        auto *icon = new QLabel(QStringLiteral("▤"), tile); icon->setFixedSize(34, 34); icon->setAlignment(Qt::AlignCenter); icon->setStyleSheet(QStringLiteral("background:%1; color:#554486; border-radius:11px; font-size:18px;").arg(colors.at(index % colors.size())));
        auto *cardTitle = new QLabel(root.title.isEmpty() ? QStringLiteral("Без названия") : root.title, tile); cardTitle->setStyleSheet(QStringLiteral("font-size:16px; font-weight:650; color:#29262E; border:0;")); cardTitle->setWordWrap(true); cardTitle->setMaximumHeight(42);
        auto children = descendants(root.id);
        QString preview;
        for (const auto &child : children) if (!child.markdown.trimmed().isEmpty()) { preview = child.markdown; break; }
        preview.remove(QRegularExpression(QStringLiteral("[#*_`>]")));
        auto *snippet = new QLabel(preview.isEmpty() ? QStringLiteral("Пока нет текста") : preview, tile); snippet->setWordWrap(true); snippet->setMaximumHeight(42); snippet->setStyleSheet(QStringLiteral("font-size:12px; color:#79747E; border:0;"));
        auto *meta = new QLabel(QStringLiteral("%1 блоков   ·   %2").arg(children.size()).arg(QDate::currentDate().toString(QStringLiteral("d MMM"))), tile); meta->setStyleSheet(QStringLiteral("font-size:11px; color:#938E98; border:0;"));
        layout->addWidget(icon, 0, Qt::AlignLeft); layout->addWidget(cardTitle); layout->addWidget(snippet, 1); layout->addWidget(meta);
        tile->installEventFilter(this); tile->setProperty("noteId", root.id);
        for (QObject *child : tile->children()) if (auto *widget = qobject_cast<QWidget *>(child)) { widget->installEventFilter(this); widget->setProperty("noteId", root.id); }
        tileGrid_->addWidget(tile, index / 3, index % 3); ++index;
    }
}

void MainWindow::searchChanged(const QString &text) { rebuildLibrary(text); }

void MainWindow::createNote() {
    QString error; const qint64 id = store_.create(0, QStringLiteral("Без названия"), &error);
    if (!id) { QMessageBox::warning(this, QStringLiteral("Не удалось создать заметку"), error); return; }
    blocks_ = store_.all(); openNote(id);
}

void MainWindow::openNote(qint64 id) {
    blocks_ = store_.all();
    currentNoteId_ = id;
    for (const auto &block : blocks_) if (block.id == id) {
        loading_ = true; noteTitle_->setText(block.title); noteTags_->setText(block.tags); loading_ = false; break;
    }
    buildNoteCells(); pages_->setCurrentWidget(notePage_);
}

void MainWindow::returnToLibrary() {
    saveNoteMetadata();
    for (auto it = editors_.begin(); it != editors_.end(); ++it) saveCell(it.key(), it.value());
    rebuildLibrary(search_->text()); pages_->setCurrentWidget(libraryPage_);
}

void MainWindow::buildNoteCells() {
    while (QLayoutItem *item = cellsLayout_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    editors_.clear(); saveTimers_.clear(); cellRows_.clear();
    for (const auto &block : descendants(currentNoteId_)) appendCell(block);
    if (editors_.isEmpty()) addCell();
}

void MainWindow::appendCell(const NoteBlock &block, int depth, int position) {
    auto *row = new QWidget(notePage_); auto *rowLayout = new QHBoxLayout(row); rowLayout->setContentsMargins(depth * 22, 4, 0, 4); rowLayout->setSpacing(10);
    auto *marker = new QLabel(QStringLiteral("⠿"), row); marker->setFixedWidth(20); marker->setAlignment(Qt::AlignTop | Qt::AlignHCenter); marker->setStyleSheet(QStringLiteral("color:#B4AFBA; font-size:15px; padding-top:9px;")); rowLayout->addWidget(marker);
    auto *card = new QFrame(row); card->setStyleSheet(QStringLiteral("QFrame { background:white; border:1px solid #EEEAF1; border-radius:14px; } QFrame:hover { border-color:#D8D0E4; }"));
    auto *cardLayout = new QVBoxLayout(card); cardLayout->setContentsMargins(14, 5, 14, 5); cardLayout->setSpacing(0);
    auto *editor = new NotesEditor(card); editor->setMarkdown(block.markdown); editor->setProperty("blockId", block.id); editor->setMinimumHeight(48); editor->setMaximumHeight(250);
    cardLayout->addWidget(editor); rowLayout->addWidget(card, 1);
    auto *more = new QToolButton(row); more->setText(QStringLiteral("⋯")); more->setCursor(Qt::PointingHandCursor); more->setStyleSheet(QStringLiteral("QToolButton { color:#79747E; border:0; font-size:21px; padding:4px; } QToolButton:hover { color:#6750A4; background:#F1EDFA; border-radius:10px; }"));
    more->setToolTip(QStringLiteral("Действия с блоком")); rowLayout->addWidget(more, 0, Qt::AlignTop);
    auto *saveTimer = new QTimer(this); saveTimer->setSingleShot(true); saveTimer->setInterval(400);
    editors_.insert(block.id, editor); saveTimers_.insert(block.id, saveTimer);
    cellRows_.insert(block.id, row);
    connect(editor, &QTextEdit::textChanged, this, [this, id=block.id, saveTimer]{ saveStatus_->setText(QStringLiteral("Сохранение…")); saveTimer->start(); Q_UNUSED(id); });
    connect(saveTimer, &QTimer::timeout, this, [this, id=block.id, editor]{ saveCell(id, editor); });
    connect(editor, &NotesEditor::styleRequested, this, [this, editor](const QString &style){ applyStyle(editor, style); });
    connect(editor, &NotesEditor::addCellRequested, this, [this, id=block.id]{ addCell(id); });
    connect(editor, &NotesEditor::linkRequested, this, [this, editor]{ insertInternalLink(editor); });
    connect(editor, &NotesEditor::internalLinkActivated, this, &MainWindow::navigateToBlock);
    connect(more, &QToolButton::clicked, this, [this, id=block.id, more, row]{
        QMenu menu(more); menu.addAction(QStringLiteral("Добавить блок ниже"), this, [this, id]{ addCell(id); });
        menu.addAction(QStringLiteral("Добавить вложенный блок"), this, [this, id]{
            QString error; const qint64 nested = store_.create(id, QStringLiteral("Блок"), &error);
            if (nested) { blocks_ = store_.all(); for (const auto &b : blocks_) if (b.id == nested) { appendCell(b, 1); break; } }
            else statusBar()->showMessage(error, 5000);
        });
        menu.addSeparator(); menu.addAction(QStringLiteral("Удалить блок"), this, [this, id, row]{
            QString error; if (!store_.remove(id, &error)) { statusBar()->showMessage(error, 5000); return; }
            QVector<qint64> removeIds{id};
            for (qsizetype i = 0; i < removeIds.size(); ++i) for (const auto &b : blocks_) if (b.parentId == removeIds.at(i)) removeIds.push_back(b.id);
            for (qint64 removeId : removeIds) {
                if (cellRows_.contains(removeId)) cellRows_.value(removeId)->deleteLater();
                if (saveTimers_.contains(removeId)) saveTimers_.value(removeId)->stop();
                cellRows_.remove(removeId); editors_.remove(removeId); saveTimers_.remove(removeId);
            }
            blocks_ = store_.all();
        });
        menu.exec(more->mapToGlobal(QPoint(0, more->height())));
    });
    row->setProperty("blockId", block.id);
    if (position >= 0 && position < cellsLayout_->count()) cellsLayout_->insertWidget(position, row);
    else cellsLayout_->addWidget(row);
    for (const auto &nested : descendants(block.id)) appendCell(nested, depth + 1);
}

void MainWindow::addCell(qint64 afterId) {
    qint64 parentId = currentNoteId_;
    if (afterId) for (const auto &block : blocks_) if (block.id == afterId) { parentId = block.parentId; break; }
    QString error; const qint64 id = store_.create(parentId, QStringLiteral("Блок"), &error);
    if (!id) { statusBar()->showMessage(error, 5000); return; }
    if (afterId && !store_.moveAfter(id, afterId, &error)) statusBar()->showMessage(error, 5000);
    blocks_ = store_.all();
    NoteBlock created; for (const auto &block : blocks_) if (block.id == id) created = block;
    int position = -1;
    if (afterId) {
        QSet<qint64> afterSubtree{afterId};
        for (qsizetype i = 0; i < blocks_.size(); ++i) if (afterSubtree.contains(blocks_.at(i).parentId)) afterSubtree.insert(blocks_.at(i).id);
        for (int i = 0; i < cellsLayout_->count(); ++i) {
            QWidget *row = cellsLayout_->itemAt(i)->widget();
            if (row && afterSubtree.contains(row->property("blockId").toLongLong())) position = i + 1;
        }
    }
    appendCell(created, 0, position);
    editors_.value(id)->setFocus();
    cellsScroll_->verticalScrollBar()->setValue(cellsScroll_->verticalScrollBar()->maximum());
}

void MainWindow::saveCell(qint64 id, NotesEditor *editor) {
    if (!editor) return;
    NoteBlock record; bool found = false;
    for (const auto &block : blocks_) if (block.id == id) { record = block; found = true; break; }
    if (!found) for (const auto &block : store_.all()) if (block.id == id) { record = block; found = true; break; }
    if (!found) return;
    record.markdown = editor->toMarkdown(); QString error;
    if (store_.save(record, &error)) {
        for (auto &block : blocks_) if (block.id == id) block = record;
        saveStatus_->setText(QStringLiteral("Сохранено"));
    } else saveStatus_->setText(QStringLiteral("Ошибка сохранения: %1").arg(error));
}

void MainWindow::saveNoteMetadata() {
    if (loading_ || !currentNoteId_) return;
    for (auto &block : blocks_) if (block.id == currentNoteId_) {
        block.title = noteTitle_->text().trimmed(); block.tags = noteTags_->text().trimmed();
        QString error; store_.save(block, &error);
        saveStatus_->setText(error.isEmpty() ? QStringLiteral("Сохранено") : QStringLiteral("Ошибка сохранения"));
        return;
    }
}

void MainWindow::applyStyle(NotesEditor *editor, const QString &style) {
    QTextCursor cursor = editor->textCursor(); QTextBlockFormat block; QTextCharFormat chars;
    if (style == QStringLiteral("Полужирный")) { chars.setFontWeight(QFont::Bold); cursor.mergeCharFormat(chars); editor->setFocus(); return; }
    if (style == QStringLiteral("Курсив")) { chars.setFontItalic(true); cursor.mergeCharFormat(chars); editor->setFocus(); return; }
    if (style == QStringLiteral("Заголовок 1")) { block.setHeadingLevel(1); chars.setFontPointSize(24); chars.setFontWeight(QFont::Bold); }
    else if (style == QStringLiteral("Заголовок 2")) { block.setHeadingLevel(2); chars.setFontPointSize(19); chars.setFontWeight(QFont::Bold); }
    else if (style == QStringLiteral("Заголовок 3")) { block.setHeadingLevel(3); chars.setFontPointSize(16); chars.setFontWeight(QFont::DemiBold); }
    else if (style == QStringLiteral("Маркированный список") || style == QStringLiteral("Нумерованный список")) {
        QTextListFormat list; list.setStyle(style.startsWith(QStringLiteral("Маркированный")) ? QTextListFormat::ListDisc : QTextListFormat::ListDecimal);
        cursor.createList(list); editor->setTextCursor(cursor); editor->setFocus(); return;
    } else if (style == QStringLiteral("Цитата")) { block.setLeftMargin(24); chars.setFontItalic(true); chars.setForeground(QColor("#625D69")); }
    else if (style == QStringLiteral("Код")) { chars.setFontFamilies({QStringLiteral("SF Mono"), QStringLiteral("monospace")}); chars.setBackground(QColor("#F1EFF4")); }
    else { block.setHeadingLevel(0); block.setObjectIndex(-1); chars.setFontPointSize(15); chars.setFontWeight(QFont::Normal); chars.setFontItalic(false); chars.setBackground(Qt::transparent); }
    cursor.mergeBlockFormat(block); cursor.mergeCharFormat(chars); editor->setTextCursor(cursor); editor->setFocus();
}

void MainWindow::insertInternalLink(NotesEditor *editor) {
    QStringList choices; QHash<QString, qint64> targets;
    for (const auto &block : store_.all()) if (block.parentId == 0 && block.id != currentNoteId_) {
        const QString label = block.title + QStringLiteral("  ·  #") + QString::number(block.id); choices << label; targets.insert(label, block.id);
    }
    if (choices.isEmpty()) { QMessageBox::information(this, QStringLiteral("Ссылка"), QStringLiteral("Создайте ещё одну заметку, чтобы связать её с этой.")); return; }
    bool ok = false; const QString selected = QInputDialog::getItem(this, QStringLiteral("Внутренняя ссылка"), QStringLiteral("Куда перейти"), choices, 0, false, &ok);
    if (!ok) return;
    QTextCharFormat format; format.setAnchor(true); format.setAnchorHref(QStringLiteral("blocknote://%1").arg(targets.value(selected)));
    format.setForeground(QColor(primary)); format.setFontUnderline(true);
    QTextCursor cursor = editor->textCursor(); cursor.insertText(selected.section(QStringLiteral("  ·  #"), 0, 0), format);
}

void MainWindow::navigateToBlock(qint64 id) { openNote(id); }

void MainWindow::deleteCurrentNote() {
    if (!currentNoteId_) return;
    if (QMessageBox::question(this, QStringLiteral("Удалить заметку?"), QStringLiteral("Все блоки этой заметки будут удалены.")) != QMessageBox::Yes) return;
    QString error; if (!store_.remove(currentNoteId_, &error)) { statusBar()->showMessage(error, 5000); return; }
    currentNoteId_ = 0; returnToLibrary();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && widget->property("noteId").isValid()) openNote(widget->property("noteId").toLongLong());
    }
    return QMainWindow::eventFilter(watched, event);
}
