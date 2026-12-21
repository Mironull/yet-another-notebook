#include <gtest/gtest.h>

#include "blocknote/MainWindow.hpp"
#include "blocknote/SampleNotes.hpp"
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  QApplication app(argc, argv);
  app.setStyle("Fusion");
  app.setFont(QFont("Helvetica Neue", 14));
  return RUN_ALL_TESTS();
}
namespace blocknote {
TEST(Widgets, EditSaveAndReopen) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  MainWindow window(dir.path());
  window.show();
  window.showNote(0);
  QApplication::processEvents();
  auto* e = window.findChild<NotesEditor*>();
  ASSERT_NE(e, nullptr);
  e->setPlainText("Полиморфизм");
  e->selectAll();
  QKeyEvent bold(QEvent::KeyPress, Qt::Key_B, Qt::ControlModifier);
  QApplication::sendEvent(e, &bold);
  EXPECT_TRUE(e->toMarkdown().contains("**"));
  e->moveCursor(QTextCursor::End);
  e->insertLink(42, "цель");
  EXPECT_TRUE(e->toMarkdown().contains("blocknote://42"));
  QKeyEvent add(QEvent::KeyPress, Qt::Key_Return, Qt::ControlModifier);
  QApplication::sendEvent(e, &add);
  window.showLibrary();
  SQLiteNoteRepository r;
  ASSERT_TRUE(r.open(dir.filePath("notes.sqlite")));
  auto notes = r.list();
  ASSERT_EQ(notes.size(), 1u);
  EXPECT_EQ(notes.front()->root.children.size(), 2u);
  EXPECT_TRUE(notes.front()->root.plainText().contains("Полиморфизм"));
  window.showNote(notes.front()->root.id);
  window.showPlugins();
  window.close();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, ThemeAndToolbar) {
  QTemporaryDir dir;
  MainWindow window(dir.path());
  window.show();
  window.showNote(0);
  QApplication::processEvents();
  auto* e = window.findChild<NotesEditor*>();
  ASSERT_NE(e, nullptr);
  e->setPlainText("Важное");
  e->setFocus();
  auto* menu = window.findChild<QMenu*>("themeMenu");
  ASSERT_NE(menu, nullptr);
  for (auto* a : menu->actions()) {
    a->trigger();
    EXPECT_EQ(e->toPlainText(), "Важное");
    if (a->data().toInt() != 0)
      EXPECT_EQ(qApp->property("dark").toBool(), a->data().toInt() == 2);
  }
  QKeyEvent select(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
  QApplication::sendEvent(e, &select);
  auto* panel = window.findChild<QFrame*>("blocknoteStyles");
  ASSERT_NE(panel, nullptr);
  for (auto name :
       {"expand", "bold", "italic", "strikethrough", "remove-formatting"}) {
    auto* b = panel->findChild<QToolButton*>(name);
    ASSERT_NE(b, nullptr);
    ASSERT_FALSE(b->icon().isNull());
    b->click();
    EXPECT_TRUE(e->textCursor().hasSelection());
    if (QString(name) == "strikethrough")
      EXPECT_TRUE(e->toMarkdown().contains("~~"));
  }
  EXPECT_FALSE(e->currentCharFormat().fontStrikeOut());
  EXPECT_TRUE(QSettings(dir.filePath("ui.ini"), QSettings::IniFormat)
                  .value("toolbarExpanded")
                  .toBool());
  window.close();
}
TEST(Widgets, RestoresTheme) {
  QTemporaryDir dir;
  {
    MainWindow first(dir.path());
    auto* menu = first.findChild<QMenu*>("themeMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_EQ(menu->actions().size(), 3);
    menu->actions().at(1)->trigger();
  }
  MainWindow next(dir.path());
  EXPECT_TRUE(qApp->property("dark").toBool());
  EXPECT_GT(qApp->palette().text().color().lightness(),
            qApp->palette().base().color().lightness());
}
TEST(Widgets, LiveCounter) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(QDir(dir.path()).mkdir("plugins"));
  ASSERT_TRUE(QFile::copy(LINE_PLUGIN, dir.filePath("plugins/lines.so")));
  Id id = 0;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    ASSERT_EQ(addSamples(db), 12);
    for (auto& n : db.list())
      if (n->root.title == "Полиморфизм в C++") id = n->root.id;
  }
  ASSERT_NE(id, 0);
  MainWindow w(dir.path());
  w.show();
  auto snapshot = [&](QString name) {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
    auto folder = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
    if (!folder.isEmpty()) w.grab().save(folder + "/" + name + ".png");
  };
  snapshot("library");
  w.showNote(id);
  w.showPlugins();
  PluginManagerView* manager = nullptr;
  for (auto* widget : w.findChildren<QWidget*>())
    if (auto* view = dynamic_cast<PluginManagerView*>(widget)) manager = view;
  ASSERT_NE(manager, nullptr);
  manager->setEnabledForPlugin("org.blocknote.lines", true);
  snapshot("plugins");
  for (auto* b : manager->findChildren<QPushButton*>())
    if (b->text() == "Назад") b->click();
  auto* menu = w.findChild<QMenu*>("themeMenu");
  ASSERT_NE(menu, nullptr);
  menu->actions().at(1)->trigger();
  snapshot("dark");
  menu->actions().first()->trigger();
  auto editors = w.findChildren<NotesEditor*>();
  ASSERT_GE(editors.size(), 2);
  auto* text = editors.first();
  text->setFocus();
  QKeyEvent select(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
  QApplication::sendEvent(text, &select);
  auto* expand = w.findChild<QToolButton*>("expand");
  ASSERT_NE(expand, nullptr);
  snapshot("compact");
  expand->click();
  snapshot("editor");
  auto* code = editors[1];
  code->setFocus();
  EXPECT_FALSE(expand->isVisible());
  text->setFocus();
  EXPECT_TRUE(expand->isVisible());
  code->setFocus();
  auto* row = code->parentWidget();
  auto* count = row->findChild<QLabel*>("muted");
  ASSERT_NE(count, nullptr);
  EXPECT_TRUE(count->isVisible());
  EXPECT_TRUE(count->text().endsWith("4"));
  code->setPlainText("a\n\nb");
  EXPECT_TRUE(count->text().endsWith("3"));
  code->setPlainText("a\n");
  EXPECT_TRUE(count->text().endsWith("1"));
  code->clear();
  EXPECT_TRUE(count->text().endsWith("0"));
  auto output = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
  if (!output.isEmpty()) {
    auto* codeRow = editors[1]->parentWidget();
    for (auto* action : codeRow->findChildren<QPushButton*>()) {
      if (action->property("lucide").toString() != "ellipsis") continue;
      QTimer::singleShot(0, &w, [output] {
        if (auto* popup = QApplication::activePopupWidget()) {
          popup->grab().save(output + "/block-menu.png");
          popup->close();
        }
      });
      action->click();
      break;
    }
  }
  w.showPlugins();
  manager->setEnabledForPlugin("org.blocknote.lines", false);
  for (auto* b : manager->findChildren<QPushButton*>())
    if (b->text() == "Назад") b->click();
  EXPECT_TRUE(count->isHidden());
  w.close();
}
}  // namespace blocknote

namespace blocknote {
TEST(Widgets, NewBlockHasFixedToolbar) {
  QTemporaryDir dir;
  QSettings(dir.filePath("ui.ini"), QSettings::IniFormat)
      .setValue("pinnedToolbar", true);
  MainWindow w(dir.path());
  w.show();
  w.showNote(0);
  QApplication::processEvents();
  auto* first = w.findChild<NotesEditor*>();
  ASSERT_NE(first, nullptr);
  first->setFocus();
  QKeyEvent add(QEvent::KeyPress, Qt::Key_Return, Qt::ControlModifier);
  QApplication::sendEvent(first, &add);
  QApplication::processEvents();
  auto* current = qobject_cast<NotesEditor*>(QApplication::focusWidget());
  ASSERT_NE(current, nullptr);
  ASSERT_NE(current, first);
  auto* panel = w.findChild<QFrame*>("blocknoteStyles");
  ASSERT_NE(panel, nullptr);
  ASSERT_TRUE(panel->isVisible());
  auto* bold = panel->findChild<QToolButton*>("bold");
  ASSERT_NE(bold, nullptr);
  bold->click();
  QKeyEvent type(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
  QApplication::sendEvent(current, &type);
  EXPECT_TRUE(current->toMarkdown().contains("**a**"));
  EXPECT_TRUE(panel->isVisible());
  current->insertPlainText(QString("строка\n").repeated(70));
  QApplication::processEvents();
  auto* scroll = w.findChild<QWidget*>("sheet")->parentWidget()->parentWidget();
  auto* area = qobject_cast<QScrollArea*>(scroll);
  ASSERT_NE(area, nullptr);
  auto pos = panel->mapTo(&w, QPoint());
  EXPECT_LE(pos.y() + panel->height(), area->mapTo(&w, QPoint()).y());
  for (int i = 0; i < 8 && !area->verticalScrollBar()->maximum(); ++i)
    QApplication::processEvents();
  ASSERT_GT(area->verticalScrollBar()->maximum(), 0);
  area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
  EXPECT_EQ(pos, panel->mapTo(&w, QPoint()));
  EXPECT_TRUE(panel->isVisible());
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(current, &escape);
  EXPECT_FALSE(panel->isVisible());
  w.close();
}
TEST(Widgets, LanguageMenuKeepsEditor) {
  QTemporaryDir dir;
  Id id = 0;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    Note note;
    id = note.root.id = db.nextId();
    auto code = std::make_unique<CodeBlock>(db.nextId());
    code->code = "print(42)";
    note.root.children.push_back(std::move(code));
    ASSERT_TRUE(db.save(note));
  }
  MainWindow w(dir.path());
  w.show();
  w.showNote(id);
  QApplication::processEvents();
  auto* editor = w.findChild<NotesEditor*>();
  ASSERT_NE(editor, nullptr);
  editor->setFocus();
  editor->moveCursor(QTextCursor::End);
  editor->insertPlainText(" # test");
  editor->selectAll();
  auto* menu = w.findChild<QMenu*>("languages");
  ASSERT_NE(menu, nullptr);
  ASSERT_EQ(menu->actions().size(), 2);
  EXPECT_TRUE(menu->actions().first()->isChecked());
  auto* python = menu->actions().last();
  python->trigger();
  EXPECT_TRUE(python->isChecked());
  EXPECT_FALSE(menu->actions().first()->isChecked());
  EXPECT_EQ(editor->textCursor().selectedText(), "print(42) # test");
  EXPECT_TRUE(editor->document()->isUndoAvailable());
  EXPECT_TRUE(editor->hasFocus());
  auto folder = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
  if (!folder.isEmpty()) {
    auto* button = menu->parentWidget();
    menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    QApplication::processEvents();
    menu->grab().save(folder + "/language.png");
    menu->close();
  }
  w.showLibrary();
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
  auto saved = db.load(id);
  ASSERT_TRUE(saved);
  auto* block = dynamic_cast<CodeBlock*>(saved->root.children.front().get());
  ASSERT_NE(block, nullptr);
  EXPECT_EQ(block->language, "Python");
  EXPECT_EQ(block->code, "print(42) # test");
  w.close();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, MarkdownAndSearch) {
  TextBlock text(1);
  text.markdown = "> Цитата с `кодом` и C++\n\nЕщё код";
  NotesEditor editor(text);
  auto markdown = editor.toMarkdown();
  EXPECT_TRUE(markdown.contains("> "));
  EXPECT_TRUE(markdown.contains("`кодом`"));
  editor.highlightMatches("#cpp КОД C++");
  EXPECT_EQ(editor.extraSelections().size(), 3);
  editor.highlightMatches("");
  EXPECT_TRUE(editor.extraSelections().empty());
  EXPECT_EQ(editor.toMarkdown(), markdown);
}
TEST(Widgets, PasteImageAndToggleTask) {
  QTemporaryDir dir;
  MainWindow window(dir.path());
  window.show();
  window.showNote(0);
  QApplication::processEvents();
  auto* e = window.findChild<NotesEditor*>();
  ASSERT_TRUE(e);
  QImage input(420, 160, QImage::Format_RGB32);
  input.fill(QColor("#5988c7"));
  QMimeData data;
  data.setImageData(input);
  auto* sheet = window.findChild<QWidget*>("sheet");
  ASSERT_TRUE(sheet);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
  QPointF point(1, 1);
#else
  QPoint point(1, 1);
#endif
  QDragEnterEvent enter(point, Qt::CopyAction, &data, Qt::LeftButton,
                        Qt::NoModifier);
  QApplication::sendEvent(sheet, &enter);
  ASSERT_TRUE(enter.isAccepted());
  QDropEvent drop(QPointF(1, 1), Qt::CopyAction, &data, Qt::LeftButton,
                  Qt::NoModifier);
  QApplication::sendEvent(sheet, &drop);
  ASSERT_TRUE(drop.isAccepted());
  QApplication::processEvents();
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QApplication::processEvents();
  ASSERT_TRUE(e->toPlainText().contains(QChar::ObjectReplacementCharacter));
  QPointF hit(20, 20);
  QMouseEvent release(QEvent::MouseButtonRelease, hit, hit, Qt::LeftButton,
                      Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(e->viewport(), &release);
  auto* width = window.findChild<QSlider*>();
  ASSERT_TRUE(width);
  width->setValue(320);
  width->window()->close();
  e->moveCursor(QTextCursor::End);
  e->insertPlainText("\nСделать");
  e->toggleChecklist();
  window.showLibrary();
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
  auto notes = db.list();
  ASSERT_EQ(notes.size(), 1u);
  auto& blocks = notes.front()->root.children;
  ASSERT_EQ(blocks.size(), 1u);
  NotesEditor reopened(*blocks.front(), nullptr, dir.filePath("attachments"));
  EXPECT_TRUE(reopened.contentMarkdown().contains("[ ] Сделать"));
  auto c = reopened.textCursor();
  c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
  EXPECT_EQ(c.charFormat().toImageFormat().width(), 320);
  window.close();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, SearchAndSettings) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    ASSERT_EQ(addSamples(db), 12);
  }
  MainWindow window(dir.path());
  window.show();
  QApplication::processEvents();
  auto capture = [&](QWidget* target, QString name) {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
    auto folder = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
    if (!folder.isEmpty()) target->grab().save(folder + "/" + name + ".png");
  };
  auto* settings = window.findChild<QMenu*>("settingsMenu");
  ASSERT_TRUE(settings);
  settings->popup(window.mapToGlobal(QPoint(750, 60)));
  capture(settings, "settings");
  settings->close();
  auto* search = window.findChild<QLineEdit*>("librarySearch");
  ASSERT_TRUE(search);
  search->setText("#cpp virtual");
  emit search->textEdited(search->text());
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  capture(&window, "search");
  auto tiles = window.findChildren<QPushButton*>("tile");
  ASSERT_FALSE(tiles.empty());
  QPushButton* result = nullptr;
  for (auto* b : tiles)
    if (b->accessibleName() == "Полиморфизм в C++") result = b;
  ASSERT_TRUE(result);
  result->click();
  QApplication::processEvents();
  bool found = false;
  for (auto* e : window.findChildren<NotesEditor*>())
    if (!e->extraSelections().empty()) found = true;
  EXPECT_TRUE(found);
  for (auto* b : window.findChildren<QPushButton*>())
    if (b->property("lucide").toString() == "search") b->click();
  auto* local = window.findChild<QLineEdit*>("localSearch");
  ASSERT_TRUE(local);
  ASSERT_TRUE(local->isVisible());
  local->setText("Shape");
  capture(&window, "find");
  auto* code = window.findChildren<NotesEditor*>()[1];
  ASSERT_TRUE(code->toPlainText().contains("Shape"));
  EXPECT_GE(code->extraSelections().size(), 2);
  EXPECT_GE(code->height(), int(code->document()->size().height()));
  emit local->returnPressed();
  EXPECT_EQ(code->extraSelections().last().cursor.selectedText(), "Shape");
  window.close();
}
TEST(Widgets, SlashAndUndo) {
  QTemporaryDir dir;
  MainWindow window(dir.path());
  window.show();
  window.showNote(0);
  QApplication::processEvents();
  auto* e = window.findChild<NotesEditor*>();
  ASSERT_TRUE(e);
  e->setFocus();
  QKeyEvent slash(QEvent::KeyPress, Qt::Key_Slash, Qt::NoModifier, "/");
  QApplication::sendEvent(e, &slash);
  auto* menu = e->findChild<QMenu*>("slashMenu");
  ASSERT_TRUE(menu);
  auto folder = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
  if (!folder.isEmpty()) menu->grab().save(folder + "/slash.png");
  for (auto* a : menu->actions())
    if (a->text() == "Список задач") a->trigger();
  menu->close();
  EXPECT_EQ(e->textCursor().blockFormat().marker(),
            QTextBlockFormat::MarkerType::Unchecked);
  e->insertPlainText("Подготовить конспект");
  EXPECT_TRUE(e->contentMarkdown().contains("[ ] Подготовить"));
  if (!folder.isEmpty()) {
    auto* themes = window.findChild<QMenu*>("themeMenu");
    ASSERT_TRUE(themes);
    for (auto* a : themes->actions()) {
      if (!a->data().toInt()) continue;
      a->trigger();
      QApplication::processEvents();
      e->parentWidget()->grab().save(folder + (a->data().toInt() == 1
                                                   ? "/task-light.png"
                                                   : "/task-dark.png"));
    }
  }
  e->undo();
  e->undo();
  EXPECT_EQ(e->textCursor().blockFormat().marker(),
            QTextBlockFormat::MarkerType::NoMarker);
  window.showLibrary();
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
  auto list = db.list();
  ASSERT_EQ(list.size(), 1u);
  ASSERT_EQ(list.at(0)->root.children.size(), 1u);
  EXPECT_EQ(list.at(0)->root.children.front()->kind(), Kind::Text);
  window.close();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, RestoreFromSettings) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    Note n;
    n.root.id = 1;
    n.root.title = "Заметка из корзины";
    ASSERT_TRUE(db.save(n));
    ASSERT_TRUE(db.remove(1));
  }
  MainWindow w(dir.path());
  w.show();
  QApplication::processEvents();
  auto* menu = w.findChild<QMenu*>("settingsMenu");
  ASSERT_TRUE(menu);
  QAction* trash = nullptr;
  for (auto* a : menu->actions())
    if (a->text() == "Корзина") trash = a;
  ASSERT_TRUE(trash);
  QTimer::singleShot(0, &w, [] {
    auto* dialog =
        qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
    if (dialog)
      dialog->accept();
    else if (auto* other =
                 qobject_cast<QDialog*>(QApplication::activeModalWidget()))
      other->reject();
  });
  trash->trigger();
  auto* title = w.findChild<QLineEdit*>("title");
  ASSERT_TRUE(title);
  EXPECT_EQ(title->text(), "Заметка из корзины");
  w.close();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, ToolbarPlacement) {
  QTemporaryDir dir;
  {
    MainWindow w(dir.path());
    w.show();
    w.showNote(0);
    QApplication::processEvents();
    auto* choice = w.findChild<QMenu*>("toolbarPlacement");
    ASSERT_TRUE(choice);
    ASSERT_EQ(choice->actions().size(), 2);
    EXPECT_TRUE(choice->actions().first()->isChecked());
    auto* e = w.findChild<NotesEditor*>();
    ASSERT_TRUE(e);
    e->setFocus();
    e->setPlainText("первая строка");
    e->selectAll();
    for (int i = 0; i < 6; ++i) QApplication::processEvents();
    auto* panel = w.findChild<QFrame*>("blocknoteStyles");
    ASSERT_TRUE(panel);
    EXPECT_TRUE(panel->isVisible());
    auto* area = w.findChild<QWidget*>("sheet")->parentWidget();
    auto rect = [&](QWidget* widget) {
      return QRect(widget->mapTo(&w, QPoint()), widget->size());
    };
    EXPECT_TRUE(rect(area).contains(rect(panel)));
    EXPECT_FALSE(rect(panel).intersects(rect(e)));
    choice->actions().last()->trigger();
    for (int i = 0; i < 6; ++i) QApplication::processEvents();
    EXPECT_LT(rect(panel).bottom(), rect(area).top());
    EXPECT_EQ(e->textCursor().selectedText(), "первая строка");
    choice->actions().first()->trigger();
    for (int i = 0; i < 6; ++i) QApplication::processEvents();
    EXPECT_TRUE(rect(area).contains(rect(panel)));
    QKeyEvent add(QEvent::KeyPress, Qt::Key_Return, Qt::ControlModifier);
    QApplication::sendEvent(e, &add);
    for (int i = 0; i < 6; ++i) QApplication::processEvents();
    auto* next = qobject_cast<NotesEditor*>(QApplication::focusWidget());
    ASSERT_TRUE(next);
    EXPECT_NE(next, e);
    panel = w.findChild<QFrame*>("blocknoteStyles");
    ASSERT_TRUE(panel);
    EXPECT_TRUE(panel->isVisible());
    choice->actions().last()->trigger();
    w.close();
  }
  MainWindow reopened(dir.path());
  auto* menu = reopened.findChild<QMenu*>("toolbarPlacement");
  ASSERT_TRUE(menu);
  EXPECT_TRUE(menu->actions().last()->isChecked());
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, InlineFiles) {
  QTemporaryDir dir;
  QString folder = dir.filePath("attachments");
  TextBlock b(1);
  NotesEditor e(b, nullptr, folder);
  e.insertPlainText("До ");
  QFile source(dir.filePath("конспект] 1.txt"));
  for (int n = 0; n < 2; n++) {
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write(QByteArray::number(n));
    source.close();
    QMimeData data;
    data.setUrls({QUrl::fromLocalFile(source.fileName())});
    e.insertAttachment(&data);
    e.insertPlainText(" ");
  }
  e.insertPlainText("После");
  ASSERT_TRUE(source.remove());
  b.markdown = e.contentMarkdown();
  EXPECT_EQ(b.markdown.count("yan:"), 2);
  NotesEditor loaded(b, nullptr, folder);
  EXPECT_EQ(loaded.toPlainText(), "До конспект] 1.txt конспект] 1.txt После")
      << b.markdown.toStdString();
  EXPECT_EQ(loaded.contentMarkdown().count("yan:"), 2);
  EXPECT_EQ(QDir(folder).entryList(QDir::Files).size(), 2);
}
TEST(Widgets, TagTabOrder) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository repo;
    ASSERT_TRUE(repo.open(dir.filePath("notes.sqlite")));
    ASSERT_GT(repo.ensureTag("Учёба"), 0);
    ASSERT_GT(repo.ensureTag("Проекты"), 0);
  }
  {
    MainWindow window(dir.path());
    window.show();
    auto* tabs = window.findChild<QTabBar*>("tagTabs");
    ASSERT_TRUE(tabs);
    ASSERT_EQ(tabs->count(), 4);
    tabs->moveTab(3, 2);
    window.close();
  }
  MainWindow window(dir.path());
  window.show();
  auto* tabs = window.findChild<QTabBar*>("tagTabs");
  ASSERT_TRUE(tabs);
  EXPECT_EQ(tabs->tabText(2), "Проекты");
  window.close();
}
TEST(Widgets, ChecklistRoundTrip) {
  TextBlock b(1);
  b.markdown = "- [x] Первый\n- [ ] Второй";
  NotesEditor e(b);
  e.moveCursor(QTextCursor::End);
  QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");
  QApplication::sendEvent(&e, &enter);
  b.markdown = e.contentMarkdown();
  NotesEditor restored(b);
  using Marker = QTextBlockFormat::MarkerType;
  EXPECT_EQ(restored.document()->begin().blockFormat().marker(),
            Marker::Checked);
  EXPECT_EQ(restored.document()->blockCount(), 3);
  EXPECT_EQ(restored.document()->lastBlock().blockFormat().marker(),
            Marker::Unchecked)
      << b.markdown.toStdString();
}
}  // namespace blocknote
namespace blocknote {
TEST(Widgets, ClickChecklist) {
  TextBlock b(1);
  b.markdown = "- [ ] Задание";
  NotesEditor e(b);
  e.show();
  QApplication::processEvents();
  e.moveCursor(QTextCursor::Start);
  QPointF point =
      e.cursorRect().center() - QPoint(e.fontMetrics().height() / 2, 0);
  for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
    QMouseEvent event(
        type, point, point, Qt::LeftButton,
        type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
        Qt::NoModifier);
    QApplication::sendEvent(e.viewport(), &event);
  }
  EXPECT_TRUE(e.contentMarkdown().contains("[x] Задание"))
      << e.contentMarkdown().toStdString();
  e.undo();
  EXPECT_TRUE(e.contentMarkdown().contains("[ ] Задание"));
}
TEST(Widgets, EmptyChecklist) {
  TextBlock b(1);
  NotesEditor e(b);
  e.toggleChecklist();
  b.markdown = e.contentMarkdown();
  NotesEditor restored(b);
  EXPECT_EQ(restored.textCursor().blockFormat().marker(),
            QTextBlockFormat::MarkerType::Unchecked)
      << b.markdown.toStdString();
  EXPECT_TRUE(restored.toPlainText().isEmpty());
}
}  // namespace blocknote
namespace blocknote {
namespace {
void settleTags() {
  for (int i = 0; i < 6; i++) QApplication::processEvents();
}
QPushButton* tagBadge(TagPicker* picker, QString name) {
  for (auto* b : picker->findChildren<QPushButton*>())
    if (b->isVisible() && b->toolTip() == name) return b;
  return nullptr;
}
QStringList tileTitles(MainWindow& w) {
  settleTags();
  QStringList titles;
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible()) titles << b->accessibleName();
  return titles;
}
}  // namespace
TEST(Widgets, PickTagsAndFilter) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    for (Id i = 1; i <= 4; i++) {
      Note n;
      n.root.id = i;
      n.root.title = QString::number(i);
      n.root.tags =
          QStringList{"Учёба, C++, Qt", "Учёба, C++", "Покупки", "C++, Qt"}.at(
              i - 1);
      ASSERT_TRUE(db.save(n));
    }
  }
  QSettings(dir.filePath("pins.ini"), QSettings::IniFormat)
      .setValue("pin/3", true);
  MainWindow w(dir.path());
  w.show();
  settleTags();
  auto* picker = w.findChild<TagPicker*>();
  ASSERT_TRUE(picker);
  auto* filter = w.findChild<QPushButton*>("filterTags");
  ASSERT_TRUE(filter);
  EXPECT_EQ(tileTitles(w).first(), "3");
  filter->click();
  settleTags();
  for (auto name : {"C++", "Qt"}) {
    ASSERT_TRUE(tagBadge(picker, name));
    tagBadge(picker, name)->click();
    settleTags();
    ASSERT_TRUE(picker->isVisible());
    ASSERT_TRUE(tagBadge(picker, name));
  }
  picker->close();
  EXPECT_EQ(tileTitles(w).size(), 2);
  auto* tabs = w.findChild<QTabBar*>("tagTabs");
  ASSERT_TRUE(tabs);
  tabs->setCurrentIndex(2);
  EXPECT_EQ(tileTitles(w), QStringList{"1"});
  tabs->setCurrentIndex(1);
  EXPECT_TRUE(tileTitles(w).isEmpty());
  tabs->setCurrentIndex(0);
  settleTags();
  for (auto* b : w.findChildren<QPushButton*>("tile"))
    if (b->isVisible() && b->accessibleName() == "1") {
      auto* pin = b->findChild<QPushButton*>();
      ASSERT_TRUE(pin);
      pin->click();
      break;
    }
  EXPECT_EQ(tileTitles(w).first(), "1");
  tabs->setCurrentIndex(1);
  EXPECT_EQ(tileTitles(w), QStringList{"1"});
  w.showNote(1);
  settleTags();
  auto* add = w.findChild<QPushButton*>("tags");
  ASSERT_TRUE(add);
  add->click();
  settleTags();
  ASSERT_TRUE(tagBadge(picker, "Qt"));
  tagBadge(picker, "Qt")->click();
  settleTags();
  picker->findChild<QPushButton*>("createTag")->click();
  auto* input = picker->findChild<QLineEdit*>("tagName");
  ASSERT_TRUE(input);
  input->setText("Новый тег");
  input->returnPressed();
  settleTags();
  ASSERT_TRUE(tagBadge(picker, "Новый тег"));
  picker->close();
  w.showLibrary();
  EXPECT_TRUE(tileTitles(w).isEmpty());
  SQLiteNoteRepository db;
  ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
  auto n = db.load(1);
  ASSERT_TRUE(n);
  EXPECT_TRUE(n->root.tags.contains("Новый тег"));
  EXPECT_FALSE(n->root.tags.contains("Qt"));
}
TEST(Widgets, TagPickerAndOrder) {
  QTemporaryDir dir;
  {
    SQLiteNoteRepository db;
    ASSERT_TRUE(db.open(dir.filePath("notes.sqlite")));
    ASSERT_EQ(addSamples(db), 12);
  }
  auto out = qEnvironmentVariable("BLOCKNOTE_SCREENSHOTS");
  {
    MainWindow w(dir.path());
    w.show();
    settleTags();
    auto* filter = w.findChild<QPushButton*>("filterTags");
    filter->click();
    settleTags();
    auto* picker = w.findChild<TagPicker*>();
    ASSERT_TRUE(picker);
    ASSERT_TRUE(tagBadge(picker, "учёба"));
    tagBadge(picker, "учёба")->click();
    settleTags();
    if (!out.isEmpty()) {
      picker->grab().save(out + "/tag-picker.png");
      w.grab().save(out + "/library-filter.png");
    }
    picker->close();
    auto* sort = w.findChild<QPushButton*>("libraryOrder");
    ASSERT_TRUE(sort);
    sort->menu()->actions().last()->trigger();
    settleTags();
    EXPECT_EQ(sort->text(), "Сначала старые");
    auto* theme = w.findChild<QMenu*>("themeMenu");
    ASSERT_TRUE(theme);
    for (auto* action : theme->actions())
      if (action->data().toInt() == 2) action->trigger();
    filter->click();
    settleTags();
    if (!out.isEmpty()) picker->grab().save(out + "/tag-dark.png");
    picker->close();
  }
  MainWindow w(dir.path());
  w.show();
  settleTags();
  EXPECT_EQ(w.findChild<QPushButton*>("libraryOrder")->text(),
            "Сначала старые");
}
}  // namespace blocknote
