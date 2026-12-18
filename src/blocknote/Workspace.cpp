#include "blocknote/Icons.hpp"
#include "blocknote/MainWindow.hpp"
#include "blocknote/Media.hpp"
namespace blocknote {
namespace {
QString attachments(QString path) {
  return path + "/attachments";
}
bool linksTo(const CompositeBlock& group, const QRegularExpression& target) {
  for (auto& b : group.children) {
    if (auto* text = dynamic_cast<TextBlock*>(b.get())) {
      if (target.match(text->markdown).hasMatch()) return true;
    } else if (auto* nested = dynamic_cast<CompositeBlock*>(b.get())) {
      if (linksTo(*nested, target)) return true;
    }
  }
  return false;
}
}  // namespace
void MainWindow::positionToolbar() {
  auto* editor = toolbarEditor.data();
  if (!editor) {
    toolbarHost->hide();
    return;
  }
  if (pinnedToolbar) {
    toolbarHost->show();
    return;
  }
  auto* paper = toolbarHost->parentWidget();
  auto* viewport = scroll->viewport();
  QRect bounds(viewport->mapTo(paper, QPoint()), viewport->size());
  auto cursor = editor->textCursor();
  auto line = [editor, paper](QTextCursor c) {
    QRect rect = editor->cursorRect(c);
    rect.moveTopLeft(editor->viewport()->mapTo(paper, rect.topLeft()));
    return rect;
  };
  auto first = cursor, last = cursor;
  first.setPosition(cursor.selectionStart());
  last.setPosition(cursor.selectionEnd());
  auto start = line(first), end = line(last);
  if (end.bottom() < bounds.top() || start.top() > bounds.bottom()) {
    toolbarHost->hide();
    return;
  }
  toolbarHost->layout()->activate();
  auto size = toolbarHost->layout()->sizeHint();
  int x = editor->viewport()->mapTo(paper, QPoint()).x();
  if (cursor.hasSelection()) x = start.x();
  x = qBound(bounds.left(), x,
             qMax(bounds.left(), bounds.right() - size.width()));
  QRect block(editor->mapTo(paper, QPoint()), editor->size());
  // У короткого блока оставляем свободным всё поле ввода.
  if (block.height() < bounds.height() / 2 && bounds.contains(block)) {
    start.setTop(block.top());
    end.setBottom(block.bottom());
  }
  int y = start.top() - size.height() - 8;
  if (y < bounds.top()) {
    y = end.bottom() + 8;
    if (y + size.height() > bounds.bottom()) {
      // При большом выделении держим панель у противоположного края.
      y = line(cursor).center().y() > bounds.center().y()
              ? bounds.top()
              : bounds.bottom() - size.height();
    }
  }
  toolbarHost->setGeometry(QRect(QPoint(x, y), size));
  toolbarHost->show();
  toolbarHost->raise();
}
void MainWindow::showSettings() {
  auto* b = settingsMenu->parentWidget();
  settingsMenu->popup(b->mapToGlobal(QPoint(0, b->height())));
}
void MainWindow::configureFonts() {
  QSettings prefs(path + "/ui.ini", QSettings::IniFormat);
  QDialog dialog(this);
  dialog.setWindowTitle("Шрифты редактора");
  auto* form = new QFormLayout(&dialog);
  QSpinBox body, code;
  for (auto* field : {&body, &code}) {
    field->setRange(12, 28);
    field->setSuffix(" px");
  }
  body.setValue(prefs.value("bodySize", 17).toInt());
  code.setValue(prefs.value("codeSize", 15).toInt());
  QFontComboBox family;
  family.setFontFilters(QFontComboBox::MonospacedFonts);
  family.setCurrentFont(QFont(prefs.value("codeFont", "Menlo").toString()));
  form->addRow("Текст", &body);
  form->addRow("Код", &code);
  form->addRow("Шрифт кода", &family);
  QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  form->addRow(&buttons);
  connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  if (!dialog.exec()) return;
  prefs.setValue("bodySize", body.value());
  prefs.setValue("codeSize", code.value());
  prefs.setValue("codeFont", family.currentFont().family());
  for (auto* e : editors) setEditorFont(e);
}
void MainWindow::setEditorFont(NotesEditor* editor) {
  QSettings prefs(path + "/ui.ini", QSettings::IniFormat);
  bool code = !editor->acceptRichText();
  int size = qBound(
      12, prefs.value(code ? "codeSize" : "bodySize", code ? 15 : 17).toInt(),
      28);
  QString font = prefs.value("codeFont", "Menlo").toString().remove(QChar(39));
  QString style = QString(
                      "QTextEdit{border:none;padding:0;background:transparent;"
                      "font-size:%1px;")
                      .arg(size);
  if (code) style += "font-family:'" + font + "';";
  editor->setStyleSheet(style + "}");
}
void MainWindow::showTrash() {
  if (!flush()) return;
  auto notes = repo.trash();
  if (!repo.error.isEmpty()) {
    error(repo.error);
    return;
  }
  if (notes.empty()) {
    QMessageBox::information(this, "Корзина", "Корзина пуста.");
    return;
  }
  QStringList titles;
  for (auto& n : notes)
    titles << (n->root.title.isEmpty() ? QString("Без названия")
                                       : n->root.title) +
                  " · " + QString::number(n->root.id);
  QInputDialog dialog(this);
  dialog.setWindowTitle("Корзина");
  dialog.setLabelText("Выберите заметку для восстановления");
  dialog.setComboBoxItems(titles);
  dialog.setOption(QInputDialog::UseListViewForComboBoxItems);
  dialog.setOkButtonText("Восстановить");
  dialog.setCancelButtonText("Закрыть");
  dialog.resize(450, 320);
  if (!dialog.exec()) return;
  int index = titles.indexOf(dialog.textValue());
  if (index < 0) return;
  Id id = notes[index]->root.id;
  if (!repo.restore(id)) {
    error(repo.error);
    return;
  }
  showNote(id);
}
void MainWindow::showBacklinks() {
  if (!flush()) return;
  auto id = service.note->root.id;
  QRegularExpression re(QString(R"(\]\(blocknote://%1\))").arg(id));
  QMenu menu(this);
  styleMenu(&menu);
  for (auto& n : repo.list()) {
    if (n->root.id == id || !linksTo(n->root, re)) continue;
    auto name = n->root.title;
    menu.addAction(name.isEmpty() ? "Без названия" : name.replace("&", "&&"))
        ->setData(n->root.id);
  }
  if (!repo.error.isEmpty()) {
    error(repo.error);
    return;
  }
  if (menu.isEmpty())
    menu.addAction("На эту заметку пока нет ссылок")->setEnabled(false);
  auto* b = qobject_cast<QWidget*>(sender());
  auto* a =
      menu.exec(b ? b->mapToGlobal(QPoint(0, b->height())) : QCursor::pos());
  if (a) showNote(a->data().toLongLong());
}
void MainWindow::exportCurrent() {
  if (!flush()) return;
  QFileDialog dialog(this, "Экспорт заметки");
  dialog.setAcceptMode(QFileDialog::AcceptSave);
  dialog.setNameFilters({"Markdown (*.md)", "PDF (*.pdf)"});
  dialog.setDefaultSuffix("md");
  connect(&dialog, &QFileDialog::filterSelected, &dialog,
          [&dialog](QString filter) {
            dialog.setDefaultSuffix(filter.startsWith("PDF") ? "pdf" : "md");
          });
  auto name = title->text().trimmed().replace('/', '-');
  dialog.selectFile(name.isEmpty() ? "Заметка" : name);
  if (!dialog.exec()) return;
  QString message;
  if (!exportNote(*service.note, attachments(path),
                  dialog.selectedFiles().first(), message))
    error(message);
  else
    statusBar()->showMessage("Заметка экспортирована", 3000);
}
void MainWindow::findInNote(int step) {
  if (!findBar->isVisible()) return;
  QString term = findText->text().trimmed();
  struct Match {
    Id id;
    int start, length;
  };
  QVector<Match> matches;
  for (auto id : order) {
    auto* e = editors.value(id);
    if (e) {
      QList<QTextEdit::ExtraSelection> highlights;
      if (!term.isEmpty()) {
        auto cursor = e->document()->find(term);
        while (!cursor.isNull()) {
          QTextEdit::ExtraSelection mark;
          mark.cursor = cursor;
          mark.format.setBackground(qApp->palette().highlight());
          mark.format.setForeground(qApp->palette().highlightedText());
          highlights.append(mark);
          matches.append({id, cursor.selectionStart(), int(term.size())});
          cursor = e->document()->find(term, cursor);
        }
      }
      if (!term.isEmpty())
        for (auto b = e->document()->begin(); b.isValid(); b = b.next()) {
          for (auto it = b.begin(); !it.atEnd(); ++it) {
            auto fragment = it.fragment();
            auto format = fragment.charFormat();
            if (!format.isImageFormat()) continue;
            auto file = Attachment::fromUrl(
                format.stringProperty(QTextFormat::UserProperty));
            if ((file.name + " " + file.caption)
                    .contains(term, Qt::CaseInsensitive))
              matches.append({id, fragment.position(), 1});
          }
        }
      e->setExtraSelections(highlights);
      continue;
    }
  }
  if (matches.isEmpty()) {
    matchIndex = -1;
    found->setText(term.isEmpty() ? "" : "Нет совпадений");
    return;
  }
  int count = int(matches.size());
  matchIndex = step ? (matchIndex + step + count) % count : 0;
  auto match = matches[matchIndex];
  found->setText(QString("%1 / %2").arg(matchIndex + 1).arg(count));
  if (auto* e = editors.value(match.id)) {
    QTextEdit::ExtraSelection active;
    active.cursor = e->textCursor();
    active.cursor.setPosition(match.start);
    active.cursor.setPosition(match.start + match.length,
                              QTextCursor::KeepAnchor);
    active.format.setBackground(QColor("#ffb34e"));
    active.format.setForeground(QColor("#302000"));
    auto marks = e->extraSelections();
    marks.append(active);
    e->setExtraSelections(marks);
    auto point = e->viewport()->mapTo(scroll->widget(),
                                      e->cursorRect(active.cursor).center());
    scroll->ensureVisible(point.x(), point.y(), 10, 70);
  }
}
void MainWindow::slash(Id id) {
  auto* e = editors.value(id);
  if (!e) return;
  auto* commands = new QMenu(e);
  styleMenu(commands);
  commands->setObjectName("slashMenu");
  commands->setAttribute(Qt::WA_DeleteOnClose);
  commands->addAction(lucide("square-check"), "Список задач", e,
                      &NotesEditor::toggleChecklist);
  commands->addAction(lucide("paperclip"), "Прикрепить файл…", e,
                      [e] { e->insertAttachment(); });
  if (e->document()->isEmpty())
    commands->addAction(lucide("code"), "Блок кода", e, [this, id] {
      auto& n = *service.note;
      auto* p = n.parent(id);
      if (!p) return;
      int pos = n.index(id);
      controller.history.beginMacro("Изменить тип блока");
      controller.apply(new DeleteCommand(n, id));
      add(p->id, pos, Kind::Code);
      controller.history.endMacro();
    });
  commands->addSeparator();
  commands->addAction("Вставить /", e, [e] { e->insertPlainText("/"); });
  commands->popup(e->viewport()->mapToGlobal(e->cursorRect().bottomLeft()));
}
void MainWindow::enableMove(QWidget* row, QBoxLayout* layout, Id id) {
  rows[id] = row;
  row->setProperty("blockId", id);
  row->setAcceptDrops(true);
  row->installEventFilter(this);
  auto* grip = new QToolButton;
  grip->setProperty("dragId", id);
  grip->setProperty("lucide", "grip-vertical");
  grip->setIcon(lucide("grip-vertical"));
  grip->setFixedSize(23, 34);
  grip->setToolTip("Перетащить блок");
  grip->setCursor(Qt::OpenHandCursor);
  grip->installEventFilter(this);
  layout->addWidget(grip, 0, Qt::AlignTop);
}
bool MainWindow::eventFilter(QObject* obj, QEvent* event) {
  auto* widget = qobject_cast<QWidget*>(obj);
  if (!widget) return false;
  if ((event->type() == QEvent::LayoutRequest && widget == toolbarHost) ||
      (event->type() == QEvent::Resize && widget == scroll->viewport()))
    QTimer::singleShot(0, this, &MainWindow::positionToolbar);
  if (event->type() == QEvent::DragLeave || event->type() == QEvent::Drop)
    if (widget->property("blockId").isValid()) widget->setStyleSheet({});
  const QString type = "application/x-yan-block";
  auto source = widget->property("dragId").toLongLong();
  if (source && event->type() == QEvent::MouseButtonPress)
    dragStart = static_cast<QMouseEvent*>(event)->pos();
  if (source && event->type() == QEvent::MouseMove) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (mouse->buttons().testFlag(Qt::LeftButton) &&
        (mouse->pos() - dragStart).manhattanLength() >=
            QApplication::startDragDistance()) {
      auto* drag = new QDrag(widget);
      auto* data = new QMimeData;
      data->setData(type, QByteArray::number(source));
      drag->setMimeData(data);
      QPointer<QDrag> guard(drag);
      drag->exec(Qt::MoveAction);
      if (guard) guard->deleteLater();
      return true;
    }
  }
  if (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove &&
      event->type() != QEvent::Drop)
    return false;
  if (!service.note) return false;
  auto* drop = static_cast<QDropEvent*>(event);
  auto* data = drop->mimeData();
  auto* origin = qobject_cast<QWidget*>(drop->source());
  bool internal = data->hasFormat(type) && origin && isAncestorOf(origin);
  if (!internal && !data->hasImage() && !data->hasUrls() &&
      !data->hasFormat("image/svg+xml"))
    return false;
  auto& n = *service.note;
  Id dest = widget->property("blockId").toLongLong();
  auto* parent = dest ? n.parent(dest) : &n.root;
  if (!parent) return false;
  int pos =
      dest ? n.index(dest) + int(drop->position().y() > widget->height() / 2)
           : int(parent->children.size());
  if (internal) {
    Id id = origin->property("dragId").toLongLong();
    if (!id || id == dest || !n.parent(id)) return false;
    for (auto* p = parent; p; p = n.parent(p->id))
      if (p->id == id) return false;
    if (parent == n.parent(id) && pos > n.index(id)) --pos;
    if (dest && event->type() == QEvent::DragMove) {
      QString border =
          drop->position().y() > widget->height() / 2 ? "bottom" : "top";
      QString css = "border-" + border + ":2px solid palette(link);";
      if (widget->styleSheet() != css) widget->setStyleSheet(css);
    }
    drop->setDropAction(Qt::MoveAction);
    drop->accept();
    if (event->type() == QEvent::Drop &&
        (parent != n.parent(id) || pos != n.index(id))) {
      controller.apply(new MoveCommand(n, id, parent->id, pos));
      jump(id);
    }
  } else {
    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (event->type() == QEvent::Drop) {
      auto* editor = editors.value(dest);
      if (!editor || !editor->acceptRichText()) {
        editor = nullptr;
        for (auto id : order)
          if (editors.value(id) && editors[id]->acceptRichText())
            editor = editors[id];
      }
      if (!editor) {
        drop->ignore();
        return true;
      }
      editor->setFocus();
      editor->setTextCursor(editor->cursorForPosition(
          editor->viewport()->mapFrom(widget, drop->position().toPoint())));
      editor->insertAttachment(data);
    }
  }
  return true;
}
}  // namespace blocknote
