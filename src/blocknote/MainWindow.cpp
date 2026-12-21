#include "blocknote/MainWindow.hpp"

#include <QDropEvent>
#include <QMimeData>

#include "blocknote/Icons.hpp"
#include "blocknote/PluginPackage.hpp"
#include "blocknote/SampleNotes.hpp"
namespace blocknote {
namespace {
QPushButton* button(QString text, QString type = "") {
  auto* b = new QPushButton(text);
  b->setObjectName(type);
  b->setCursor(Qt::PointingHandCursor);
  b->setMinimumHeight(36);
  return b;
}
void decorate(QPushButton* b, QString name, QString hint) {
  b->setAccessibleName(hint);
  b->setToolTip(hint);
  b->setProperty("lucide", name);
  b->setIcon(lucide(name));
  b->setIconSize(QSize(19, 19));
}
QPushButton* iconButton(QString name, QString hint) {
  auto* b = button("", "icon");
  b->setFixedSize(36, 36);
  decorate(b, name, hint);
  return b;
}
QLabel* label(QString text, QString type = "") {
  auto* l = new QLabel(text);
  l->setTextFormat(Qt::PlainText);
  l->setObjectName(type);
  return l;
}
void highlightLabel(QLabel* label, QString query, bool tags) {
  QStringList patterns;
  for (QString word :
       query.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts)) {
    if (word.startsWith('#')) {
      if (tags && word.size() > 1)
        patterns << "(?<![^,#\\s])" + QRegularExpression::escape(word.mid(1)) +
                        "(?![^,#\\s])";
    } else
      patterns << QRegularExpression::escape(word);
  }
  if (patterns.isEmpty()) return;
  QString value = label->text(), html;
  QRegularExpression re(patterns.join('|'),
                        QRegularExpression::CaseInsensitiveOption);
  auto matches = re.globalMatch(value);
  int pos = 0;
  while (matches.hasNext()) {
    auto m = matches.next();
    html += value.mid(pos, m.capturedStart() - pos).toHtmlEscaped();
    html += "<span style='background-color:#ffe497;color:#352809'>" +
            m.captured().toHtmlEscaped() + "</span>";
    pos = m.capturedEnd();
  }
  if (pos) {
    label->setTextFormat(Qt::RichText);
    label->setText(html + value.mid(pos).toHtmlEscaped());
  }
}
void clearLayout(QLayout* layout) {
  while (auto* item = layout->takeAt(0)) {
    if (auto* w = item->widget()) {
      w->hide();
      w->deleteLater();
    }
    delete item;
  }
}
QScrollArea* area(QWidget* host) {
  auto* a = new QScrollArea;
  a->setWidgetResizable(true);
  a->setWidget(host);
  a->setFrameShape(QFrame::NoFrame);
  a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  return a;
}
QString display(QString name) {
  return name.trimmed().isEmpty() ? "Без названия" : name;
}
}  // namespace
bool NoteController::open(Id id) {
  if (!autosave.flush()) return false;
  if (!(id ? service.load(id) : service.create())) return false;
  history.clear();
  return true;
}
void NoteController::apply(QUndoCommand* cmd) {
  history.push(cmd);
}
ActionResult NoteController::runAction(QString key, Id id) {
  auto* b = service.note->find(id);
  if (!b) return {false, "Ячейка не найдена"};
  auto* code = dynamic_cast<CodeBlock*>(b);
  return plugins.context.invoke(
      key, {id, b->kind(), code ? code->language : QString(), b->plainText()});
}
PluginManagerView::PluginManagerView(PluginManager& m, QString dir,
                                     QWidget* parent)
    : QWidget(parent), manager(m), folder(dir) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(60, 35, 60, 40);
  auto* line = new QHBoxLayout;
  setAcceptDrops(true);
  root->addWidget(label("Установленные плагины", "heading"));
  auto* install = button("Установить пакет", "primary");
  line->addWidget(install);
  connect(install, &QPushButton::clicked, this, [this] {
    installPackage(QFileDialog::getExistingDirectory(
        this, "Выберите папку .yanplugin", {},
        QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog));
  });
  line->addStretch();
  auto* open = button("Открыть папку");
  auto* demo = button("Установить пример", "soft");
  auto* update = button("Обновить", "soft");
  for (auto* b : {open, demo, update}) line->addWidget(b);
  root->addLayout(line);
  count = label("", "muted");
  root->addWidget(count);
  root->addSpacing(18);
  auto* host = new QWidget;
  rows = new QVBoxLayout(host);
  rows->setAlignment(Qt::AlignTop);
  root->addWidget(area(host));
  auto* pathLabel = label(folder, "muted");
  pathLabel->setWordWrap(true);
  pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  root->addWidget(pathLabel);
  connect(update, &QPushButton::clicked, this, &PluginManagerView::refresh);
  connect(open, &QPushButton::clicked, this, [this] {
    QDir().mkpath(folder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
  });
  connect(demo, &QPushButton::clicked, this, [this] {
    QDir source(QCoreApplication::applicationDirPath() +
                "/../Resources/examples");
    auto files = source.entryList({"*line_count*"}, QDir::Files);
    QDir().mkpath(folder);
    if (files.isEmpty() || !QFile::copy(source.filePath(files.first()),
                                        QDir(folder).filePath(files.first())))
      QMessageBox::information(this, "Счётчик строк",
                               "Пример уже установлен или файл недоступен.");
    refresh();
  });
}
void PluginManagerView::installPackage(QString source) {
  if (source.isEmpty()) return;
  auto error = PluginPackage::install(source, folder);
  if (!error.isEmpty()) QMessageBox::warning(this, "Установка", error);
  refresh();
}
void PluginManagerView::dragEnterEvent(QDragEnterEvent* event) {
  auto urls = event->mimeData()->urls();
  if (urls.size() == 1 && urls.first().toLocalFile().endsWith(".yanplugin"))
    event->acceptProposedAction();
}
void PluginManagerView::dropEvent(QDropEvent* event) {
  auto urls = event->mimeData()->urls();
  if (urls.size() != 1) return;
  event->acceptProposedAction();
  installPackage(urls.first().toLocalFile());
}
void PluginManagerView::refresh() {
  manager.scan(folder);
  render();
}
void PluginManagerView::setEnabledForPlugin(QString id, bool on) {
  if (on)
    manager.enable(id);
  else
    manager.disable(id);
  render();
}
void PluginManagerView::render() {
  clearLayout(rows);
  auto items = manager.installed();
  int active = 0;
  for (auto info : items) {
    bool on = info.state == "Включён";
    active += on;
    auto* box = new QFrame;
    box->setObjectName("card");
    auto* line = new QHBoxLayout(box);
    line->setContentsMargins(22, 18, 22, 18);
    auto* details = new QVBoxLayout;
    details->addWidget(
        label(info.name.isEmpty() ? QFileInfo(info.path).fileName() : info.name,
              "strong"));
    auto* desc = label(
        info.error.isEmpty()
            ? (info.folder.isEmpty()
                   ? info.id
                   : info.description + " · " + info.author + " · " + info.type)
            : info.error + "  ·  " + info.path,
        "muted");
    desc->setWordWrap(true);
    details->addWidget(desc);
    line->addLayout(details, 1);
    line->addWidget(label(info.version.isEmpty() ? "—" : info.version));
    line->addSpacing(20);
    line->addWidget(label(info.state, on ? "ok" : "muted"));
    bool prepare =
        info.type == "python" && info.error.isEmpty() &&
        !QFileInfo::exists(manager.dataDir(info.id) + "/venv/.ready");
    if (on && info.type == "python") {
      auto* settings = button("Настройки", "soft");
      line->addWidget(settings);
      connect(settings, &QPushButton::clicked, this,
              [this, info] { configure(info); });
    }
    if (!info.folder.isEmpty()) {
      auto* remove = button("Удалить", "soft");
      line->addWidget(remove);
      connect(remove, &QPushButton::clicked, this, [this, info] {
        if (QMessageBox::question(this, "Удалить пакет?",
                                  "Модели, окружение и данные плагина "
                                  "останутся на диске. Продолжить?") !=
            QMessageBox::Yes)
          return;
        auto error = manager.uninstall(info, folder);
        if (!error.isEmpty()) QMessageBox::information(this, "Удаление", error);
        refresh();
      });
    }
    auto* toggle = button(prepare ? "Подготовить"
                          : on    ? "Отключить"
                                  : "Включить",
                          "soft");
    toggle->setEnabled(on || info.state == "Выключен");
    line->addWidget(toggle);
    connect(toggle, &QPushButton::clicked, this, [this, info, on, prepare] {
      if (prepare)
        prepareEnvironment(info);
      else
        setEnabledForPlugin(info.id, !on);
    });
    rows->addWidget(box);
  }
  count->setText(
      QString("Всего %1     ·     Активно %2").arg(items.size()).arg(active));
  if (items.isEmpty())
    rows->addWidget(
        label("Нет установленных плагинов. Установите пример «Счётчик строк» "
              "или добавьте модуль в папку.",
              "muted"));
}
MainWindow::MainWindow(QString directory)
    : path(directory), plugins(path + "/plugins.ini") {
  resize(1200, 820);
  setMinimumSize(930, 610);
  setWindowTitle("Yet Another Notebook");
  setProperty("settingsPath", path + "/ui.ini");
  if (!QDir().mkpath(path) || !repo.open(path + "/notes.sqlite")) {
    QMessageBox::critical(this, "Ошибка базы", repo.error);
    throw std::runtime_error("Ошибка открытия базы");
  }
  plugins.scan(path + "/plugins");
  auto* base = new QWidget;
  base->setObjectName("base");
  setCentralWidget(base);
  auto* shell = new QVBoxLayout(base);
  shell->setContentsMargins(0, 0, 0, 0);
  shell->setSpacing(0);
  auto* bar = new QFrame;

  bar->setObjectName("bar");
  auto* top = new QHBoxLayout(bar);
  top->setContentsMargins(24, 13, 24, 13);
  auto* home = iconButton("house", "Домой");
  top->addWidget(home);
  top->addStretch();
  query = new QLineEdit;
  query->setObjectName("librarySearch");
  query->setPlaceholderText("Поиск по заметкам и тегам                 ⌘ K");
  query->setClearButtonEnabled(true);
  query->setMinimumWidth(335);
  top->addWidget(query);
  semantic = button("По смыслу");
  semantic->setObjectName("semanticSearch");
  semantic->setCheckable(true);
  semantic->setToolTip("Локальный поиск по смыслу");
  top->addWidget(semantic);
  updateProvider();
  debounce.setSingleShot(true);
  debounce.setInterval(300);
  connect(&debounce, &QTimer::timeout, this, &MainWindow::startRanking);
  connect(&ranking, &QFutureWatcher<RankResult>::finished, this,
          &MainWindow::finishRanking);
  connect(semantic, &QPushButton::clicked, this, &MainWindow::showLibrary);
  top->addStretch();
  themeMenu = new QMenu(bar);
  styleMenu(themeMenu);
  themeMenu->setObjectName("themeMenu");
  auto* settings = iconButton("settings", "Настройки");
  settingsMenu = new QMenu(settings);
  styleMenu(settingsMenu);
  settingsMenu->setObjectName("settingsMenu");
  settings->setMenu(settingsMenu);
  settingsMenu->setMinimumWidth(235);
  themeMenu->setTitle("Оформление");
  settingsMenu->addMenu(themeMenu)->setProperty("lucide", "monitor");
  top->addWidget(settings);
  connect(new QShortcut(QKeySequence("Ctrl+,"), this), &QShortcut::activated,
          this, &MainWindow::showSettings);
  auto addMode = [this](QString title, QString icon, ThemeMode mode) {
    auto* action = themeMenu->addAction(title);
    action->setCheckable(true);
    action->setData(int(mode));
    action->setProperty("lucide", icon);
    connect(action, &QAction::triggered, this,
            [this, mode] { applyTheme(mode); });
  };
  addMode("Светлая", "sun", ThemeMode::Light);
  addMode("Тёмная", "moon", ThemeMode::Dark);
  addMode("Системная", "monitor", ThemeMode::System);
  connect(
      qApp->styleHints(), &QStyleHints::colorSchemeChanged, this,
      [this] {
        if (theme == ThemeMode::System) applyTheme(theme);
      },
      Qt::QueuedConnection);
  auto* fonts = settingsMenu->addAction("Шрифты редактора", this,
                                        &MainWindow::configureFonts);
  fonts->setProperty("lucide", "italic");
  auto* placement = settingsMenu->addMenu("Панель форматирования");
  styleMenu(placement);
  placement->setObjectName("toolbarPlacement");
  placement->menuAction()->setProperty("lucide", "bold");
  auto* options = new QActionGroup(placement);
  pinnedToolbar = QSettings(path + "/ui.ini", QSettings::IniFormat)
                      .value("pinnedToolbar", false)
                      .toBool();
  for (bool pinned : {false, true}) {
    auto* action = placement->addAction(pinned ? "Под тегами" : "У блока");
    options->addAction(action);
    action->setCheckable(true);
    action->setChecked(pinned == pinnedToolbar);
    action->setData(pinned);
  }
  auto* view = settingsMenu->addAction("Показывать списком");
  view->setCheckable(true);
  listMode = QSettings(path + "/ui.ini", QSettings::IniFormat)
                 .value("listMode")
                 .toBool();
  view->setChecked(listMode);
  settingsMenu->addSeparator();
  settingsMenu->addAction("Плагины", this, &MainWindow::showPlugins)
      ->setProperty("lucide", "puzzle");
  settingsMenu->addAction("Корзина", this, &MainWindow::showTrash)
      ->setProperty("lucide", "trash-2");
  auto* create = button("＋  Новая заметка", "primary");
  top->addWidget(create);
  shell->addWidget(bar);
  pages = new QStackedWidget;
  shell->addWidget(pages, 1);
  library = new QWidget;
  pages->addWidget(library);
  auto* lib = new QVBoxLayout(library);
  lib->setContentsMargins(54, 31, 54, 24);
  lib->setSpacing(19);
  auto* line = new QHBoxLayout;
  line->addWidget(label("Мои заметки", "heading"));
  total = label("", "muted");
  line->addWidget(total);
  line->addStretch();

  auto* samples = settingsMenu->addAction("Добавить примеры");
  samples->setProperty("lucide", "notebook-text");
  settingsMenu->addSeparator();
  settingsMenu->addAction("О приложении", this, [this] {
    QMessageBox::about(this, "Yet Another Notebook",
                       "Yet Another Notebook 0.3\nУчебный блокнот для macOS · "
                       "C++ и Qt 6\nИконки Lucide (ISC / MIT)");
  });
  connect(samples, &QAction::triggered, this, [this] {
    if (!flush()) return;
    int added = addSamples(repo);
    if (added < 0) {
      error(repo.error);
      return;
    }
    filter = 0;
    tagFilter.clear();
    query->clear();

    showLibrary();
    statusBar()->showMessage(added ? QString("Добавлено заметок: %1").arg(added)
                                   : "Примеры уже добавлены",
                             3500);
  });
  auto* mode = iconButton("list", "Список");
  decorate(mode, listMode ? "layout-grid" : "list",
           listMode ? "Плитка" : "Список");
  setupLibraryControls(line, lib);
  line->addWidget(mode);
  connect(view, &QAction::triggered, mode, &QPushButton::click);
  lib->addLayout(line);
  auto* filters = new QHBoxLayout;

  setupTabs(filters);
  lib->addLayout(filters);
  lib->addWidget(activeFilters);
  auto* host = new QWidget;
  grid = new QGridLayout(host);
  grid->setAlignment(Qt::AlignTop);
  grid->setContentsMargins(0, 0, 10, 0);
  grid->setSpacing(18);
  cards = area(host);
  lib->addWidget(cards, 1);
  connect(mode, &QPushButton::clicked, this, [this, mode, view] {
    listMode = !listMode;
    view->setChecked(listMode);
    QSettings(path + "/ui.ini", QSettings::IniFormat)
        .setValue("listMode", listMode);
    decorate(mode, listMode ? "layout-grid" : "list",
             listMode ? "Плитка" : "Список");
    drawCards();
  });
  canvas = new QWidget;
  pages->addWidget(canvas);
  auto* content = new QHBoxLayout(canvas);
  content->setContentsMargins(0, 0, 0, 0);
  auto* sidebar = new QWidget;
  sidebar->setFixedWidth(230);
  auto* side = new QVBoxLayout(sidebar);
  side->setContentsMargins(14, 22, 8, 16);
  auto* back = button("Все заметки", "soft");
  decorate(back, "arrow-left", "Все заметки");
  side->addWidget(back);
  side->addSpacing(22);
  side->addWidget(label("ОГЛАВЛЕНИЕ", "muted"));
  auto* nav = new QWidget;
  outline = new QVBoxLayout(nav);
  outline->setContentsMargins(0, 8, 0, 0);
  outline->setAlignment(Qt::AlignTop);
  side->addWidget(area(nav));
  content->addWidget(sidebar);
  auto* paper = new QFrame;
  paper->setObjectName("paper");

  content->addWidget(paper, 1);
  auto* right = new QVBoxLayout(paper);
  right->setContentsMargins(32, 18, 30, 12);
  auto* tools = new QHBoxLayout;
  auto* hide = iconButton("panel-left", "Оглавление");
  hide->setToolTip("Оглавление");
  tools->addWidget(hide);
  auto* undo = iconButton("undo-2", "Отменить изменение структуры");
  auto* redo = iconButton("redo-2", "Повторить изменение структуры");
  tools->addWidget(undo);
  tools->addWidget(redo);
  tools->addStretch();
  status = label("Сохранено", "ok");
  tools->addWidget(status);
  auto* remove = iconButton("trash-2", "Удалить заметку");
  auto command = [this, tools](QString icon, QString name,
                               void (MainWindow::*method)()) {
    auto* action = iconButton(icon, name);
    tools->addWidget(action);
    connect(action, &QPushButton::clicked, this, method);
  };
  command("link-horizontal", "Обратные ссылки", &MainWindow::showBacklinks);
  command("download", "Экспорт Markdown или PDF", &MainWindow::exportCurrent);
  auto* findButton = iconButton("search", "Найти в заметке · ⌘F");
  tools->insertWidget(3, findButton);
  tools->addWidget(remove);
  right->addLayout(tools);
  title = new QLineEdit;
  title->setObjectName("title");
  title->setPlaceholderText("Без названия");
  right->addWidget(title);
  tags = button("Добавить тег");
  decorate(tags, "plus", "Добавить тег");
  tags->setObjectName("tags");
  tagRow = new QWidget;
  auto* tagsLayout = new QHBoxLayout(tagRow);
  tagsLayout->setContentsMargins(0, 0, 0, 0);
  auto* holder = new QWidget;
  chips = new QHBoxLayout(holder);
  chips->setSizeConstraint(QLayout::SetMinAndMaxSize);
  chips->setContentsMargins(0, 0, 0, 0);
  chips->setAlignment(Qt::AlignLeft);
  auto* tagScroll = area(holder);
  tagScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  tagScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  tagScroll->setFixedHeight(45);
  tagScroll->setObjectName("tagScroll");
  tagsLayout->addWidget(tagScroll, 1);
  tagsLayout->addWidget(tags);

  tags->setMinimumWidth(135);
  right->addWidget(tagRow);
  setupTags();
  toolbarHost = new QWidget(paper);
  auto* toolbarLayout = new QHBoxLayout(toolbarHost);
  toolbarLayout->setContentsMargins(0, 0, 0, 0);
  toolbarLayout->setAlignment(Qt::AlignLeft);
  toolbarHost->hide();
  if (pinnedToolbar) right->addWidget(toolbarHost);
  connect(options, &QActionGroup::triggered, this,
          [this, right](QAction* action) {
            bool pinned = action->data().toBool();
            if (pinned == pinnedToolbar) return;
            pinnedToolbar = pinned;
            QSettings(path + "/ui.ini", QSettings::IniFormat)
                .setValue("pinnedToolbar", pinned);
            if (pinned)
              right->insertWidget(right->indexOf(tagRow) + 1, toolbarHost);
            else
              right->removeWidget(toolbarHost);
            right->activate();
            positionToolbar();
          });
  findText = new QLineEdit;
  connect(qApp, &QApplication::focusChanged, toolbarHost,
          [this](QWidget*, QWidget* next) {
            if (next == tags || next == title || next == findText ||
                (next && next->property("caption").toBool())) {
              toolbarEditor.clear();
              toolbarHost->hide();
            }
          });
  findBar = new QWidget;
  auto* findLayout = new QHBoxLayout(findBar);
  findLayout->setContentsMargins(0, 0, 0, 0);
  findText->setObjectName("localSearch");
  findText->setPlaceholderText("Найти в заметке");
  findText->setClearButtonEnabled(true);
  findLayout->addWidget(findText);
  found = label("", "muted");
  findLayout->addWidget(found);
  auto* prev = iconButton("chevron-up", "Предыдущее совпадение");
  auto* next = iconButton("chevron-down", "Следующее совпадение");
  auto* close = iconButton("x", "Закрыть поиск");
  for (auto* b : {prev, next, close}) findLayout->addWidget(b);
  right->addWidget(findBar);
  findBar->hide();
  auto* findShortcut = new QShortcut(QKeySequence::Find, canvas);
  findShortcut->setContext(Qt::WidgetWithChildrenShortcut);
  connect(findShortcut, &QShortcut::activated, this, [this] {
    findBar->show();
    findText->setFocus();
    findText->selectAll();
    findInNote(0);
  });
  connect(findButton, &QPushButton::clicked, findShortcut,
          &QShortcut::activated);
  connect(findText, &QLineEdit::textChanged, this, [this] { findInNote(0); });
  connect(findText, &QLineEdit::returnPressed, next, &QPushButton::click);
  connect(prev, &QPushButton::clicked, this, [this] { findInNote(-1); });
  connect(next, &QPushButton::clicked, this, [this] { findInNote(1); });
  connect(close, &QPushButton::clicked, this, [this] {
    findBar->hide();
    findText->clear();
    for (auto* e : editors) e->highlightMatches(query->text());
  });
  auto* esc = new QShortcut(QKeySequence(Qt::Key_Escape), findBar);
  esc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(esc, &QShortcut::activated, close, &QPushButton::click);
  auto* sheet = new QWidget;
  sheet->setAcceptDrops(true);
  sheet->installEventFilter(this);
  sheet->setObjectName("sheet");
  cells = new QVBoxLayout(sheet);
  cells->setSizeConstraint(QLayout::SetMinAndMaxSize);
  cells->setAlignment(Qt::AlignTop);
  cells->setSpacing(8);
  cells->setContentsMargins(0, 16, 6, 32);
  scroll = area(sheet);
  right->addWidget(scroll, 1);
  toolbarHost->installEventFilter(this);
  scroll->viewport()->installEventFilter(this);
  connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this,
          &MainWindow::positionToolbar);
  manager = new PluginManagerView(plugins, path + "/plugins", pages);
  pages->addWidget(manager);
  auto* closePlugins = button("Назад");
  decorate(closePlugins, "arrow-left", "Назад");
  static_cast<QVBoxLayout*>(manager->layout())
      ->insertWidget(0, closePlugins, 0, Qt::AlignLeft);
  connect(closePlugins, &QPushButton::clicked, this, [this] {
    updateProvider();
    if (manager->property("fromNote").toBool()) {
      for (Id id : counts.keys()) refreshLineCount(id);
      pages->setCurrentWidget(canvas);
    } else
      showLibrary();
  });
  connect(hide, &QPushButton::clicked, this,
          [sidebar] { sidebar->setVisible(!sidebar->isVisible()); });
  connect(home, &QPushButton::clicked, this, [this] {
    if (!flush()) return;
    filter = 0;
    tagFilter.clear();
    query->clear();

    showLibrary();
  });
  connect(back, &QPushButton::clicked, this, &MainWindow::showLibrary);

  connect(create, &QPushButton::clicked, this, [this] { showNote(0); });
  connect(query, &QLineEdit::textEdited, this, &MainWindow::showLibrary);
  connect(new QShortcut(QKeySequence("Ctrl+K"), this), &QShortcut::activated,
          this, [this] {
            showLibrary();
            query->setFocus();
            query->selectAll();
          });
  connect(title, &QLineEdit::textEdited, this, [this](QString v) {
    service.note->root.title = v;
    changed();
  });
  connect(&autosave.timer, &QTimer::timeout, this, [this] {
    status->setText(service.dirty ? "Не сохранено · " + repo.error
                                  : "✓ Сохранено");
  });
  auto* stack = &controller.history;
  connect(undo, &QPushButton::clicked, stack, &QUndoStack::undo);
  connect(redo, &QPushButton::clicked, stack, &QUndoStack::redo);
  connect(stack, &QUndoStack::canUndoChanged, undo, &QPushButton::setEnabled);
  connect(stack, &QUndoStack::canRedoChanged, redo, &QPushButton::setEnabled);
  undo->setEnabled(false);
  redo->setEnabled(false);
  connect(stack, &QUndoStack::indexChanged, this, [this] {
    if (service.note && pages->currentWidget() == canvas) {
      changed();
      buildCells();
    }
  });
  connect(remove, &QPushButton::clicked, this, [this] {
    if (QMessageBox::question(
            this, "Переместить в корзину?",
            "Заметку со всеми блоками можно восстановить в настройках.",
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes)
      return;
    if (!flush()) return;
    if (!service.remove()) {
      error(repo.error);
      return;
    }
    autosave.timer.stop();
    controller.history.clear();
    showLibrary();
  });
  int saved = QSettings(path + "/ui.ini", QSettings::IniFormat)
                  .value("theme", 0)
                  .toInt();
  applyTheme(ThemeMode(qBound(0, saved, 2)));
  showLibrary();
}
MainWindow::~MainWindow() {
  cancelRanking(true);
  // При уничтожении стека уже нельзя перестраивать список редакторов.
  controller.history.disconnect(this);
}
void MainWindow::error(QString msg) {
  QMessageBox::warning(this, "Yet Another Notebook",
                       msg.isEmpty() ? "Запись недоступна" : msg);
}
bool MainWindow::flush() {
  if (!autosave.flush()) {
    error(repo.error);
    return false;
  }
  status->setText("✓ Сохранено");
  return true;
}
void MainWindow::changed() {
  status->setText("Сохранение…");
  autosave.schedule();
}
void MainWindow::closeEvent(QCloseEvent* e) {
  if (flush())
    e->accept();
  else
    e->ignore();
}
void MainWindow::showPlugins() {
  if (!flush()) return;

  if (pages->currentWidget() != manager)
    manager->setProperty("fromNote", pages->currentWidget() == canvas);
  cancelRanking(true);
  manager->refresh();
  pages->setCurrentWidget(manager);
  semantic->hide();
}
void MainWindow::showLibrary() {
  updateProvider();
  if (!flush()) return;
  renderLibrary();
  if (repo.error.isEmpty()) pages->setCurrentWidget(library);
}
void MainWindow::resizeEvent(QResizeEvent* e) {
  QMainWindow::resizeEvent(e);
  if (centralWidget() && isVisible())
    QTimer::singleShot(0, this, [this] {
      if (pages->currentWidget() == library &&
          columns != std::max(1, (width() - 110) / 310))
        drawCards();
    });
}
void MainWindow::renderLibrary() {
  refreshTabs();
  QSet<QString> required;
  for (const auto& tag : catalog)
    if (tagFilter.contains(tag.id) || filter == tag.id)
      required.insert(tag.name.toCaseFolded());
  refreshFilters();
  cancelRanking(false);
  QStringList words, tags;
  auto terms =
      QRegularExpression(R"rx(#"[^"]+"|\S+)rx").globalMatch(query->text());
  while (terms.hasNext()) {
    auto part = terms.next().captured();
    if (part.startsWith('#'))
      tags << part;
    else
      words << part;
  }
  bool useModel =
      semantic->isChecked() && plugins.searchProvider() && !words.isEmpty();
  hasRanking = useModel;
  auto result = search.search(useModel ? tags.join(' ') : query->text());
  if (!repo.error.isEmpty()) {
    error(repo.error);
    return;
  }
  QSettings prefs(path + "/pins.ini", QSettings::IniFormat);
  hits.clear();
  pinnedIds.clear();
  for (const auto& h : result) {
    bool pinned = prefs.value("pin/" + QString::number(h.id)).toBool();
    if (filter == -1 && !pinned) continue;
    QSet<QString> names;
    for (const auto& name : h.tags.split(','))
      names.insert(name.trimmed().toCaseFolded());
    if (!names.contains(required)) continue;
    if (pinned) pinnedIds.insert(h.id);
    hits.append(h);
  }
  if (useModel && !hits.isEmpty()) {
    searchMessage = "Ищу по смыслу на этом Mac…";
    semantic->setProperty("request", words.join(' '));
    debounce.start();
  }
  drawCards();
}
void MainWindow::drawCards() {
  clearLayout(grid);
  auto order =
      hasRanking && bySimilarity ? LibraryOrder::Similarity : dateOrder;
  sortButton->setText(order == LibraryOrder::Similarity ? "По сходству"
                      : order == LibraryOrder::Newest   ? "Сначала новые"
                                                        : "Сначала старые");
  orderHits(hits, pinnedIds, order);
  total->setText(QString::number(hits.size()));
  columns = listMode ? 1 : std::max(1, (width() - 110) / 310);
  for (int c = 0; c < std::max(columns, grid->columnCount()); ++c)
    grid->setColumnStretch(c, c < columns ? 1 : 0);
  if (!searchMessage.isEmpty()) {
    total->clear();
    grid->addWidget(label(searchMessage, "muted"), 0, 0, 1, columns);
    return;
  }
  if (hits.isEmpty()) {
    grid->addWidget(
        label(query->text().isEmpty() && filter == 0
                  ? "Создайте первую заметку кнопкой «Новая заметка»."
                  : "Заметок не найдено",
              "muted"),
        0, 0, 1, columns);
    return;
  }
  int i = 0;
  for (auto h : hits) {
    auto* tile = button("", "tile");
    tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    tile->setFixedHeight(listMode ? 144 : 195);
    tile->setAccessibleName(h.title);
    auto* layout = new QVBoxLayout(tile);
    layout->setContentsMargins(20, 12, 18, 16);
    auto* head = new QHBoxLayout;
    auto* caption = label(h.title, "strong");
    caption->setMinimumWidth(0);
    caption->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    caption->setToolTip(h.title);
    head->addWidget(caption, 1);
    if (h.similarity) {
      auto percent = similarityPercent(*h.similarity);
      auto* badge = new QLabel(percent);
      badge->setObjectName("similarityBadge");
      badge->setStyleSheet(tagStyle(0));
      badge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
      head->addWidget(badge);
      auto hint = QString(
                      "Сходство лучшего фрагмента с запросом — %1.\nШкала от "
                      "−100 до 100 %. Это не вероятность правильного ответа.")
                      .arg(percent);
      tile->setToolTip(hint);
      tile->setAccessibleDescription(hint);
    }
    auto key = "pin/" + QString::number(h.id);
    bool pinned = pinnedIds.contains(h.id);
    auto* pin = iconButton(pinned ? "pin-off" : "pin",
                           pinned ? "Открепить" : "Закрепить");
    pin->setCheckable(true);
    pin->setChecked(pinned);
    head->addWidget(pin);
    layout->addLayout(head);

    auto* snippet =
        label(h.snippet.isEmpty() ? "Пока нет текста" : h.snippet, "muted");
    snippet->setWordWrap(!listMode);
    snippet->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(snippet, 1);
    auto* bottom = new QHBoxLayout;
    cardTags(bottom, h.tags);
    auto date = QDateTime::fromString(h.updatedAt, Qt::ISODate).toLocalTime();
    bottom->addWidget(label(date.toString("dd.MM.yy · HH:mm"), "muted"));
    layout->addLayout(bottom);
    auto highlight = query->text();
    if (semantic->isChecked())
      highlight.remove(QRegularExpression(
          R"(\b(как|в|и|по|что|на|с|для|где)\b)",
          QRegularExpression::CaseInsensitiveOption |
              QRegularExpression::UseUnicodePropertiesOption));
    highlightLabel(caption, highlight, false);
    if (!h.snippet.isEmpty()) highlightLabel(snippet, highlight, false);

    for (auto* l : tile->findChildren<QLabel*>())
      l->setAttribute(Qt::WA_TransparentForMouseEvents);
    connect(pin, &QPushButton::clicked, this, [this, key, pinned, id = h.id] {
      QSettings(path + "/pins.ini", QSettings::IniFormat)
          .setValue(key, !pinned);
      if (filter == -1) {
        renderLibrary();
        return;
      }
      if (pinned)
        pinnedIds.remove(id);
      else
        pinnedIds.insert(id);
      drawCards();
      cards->verticalScrollBar()->setValue(0);
    });
    connect(tile, &QPushButton::clicked, this,
            [this, h] { showNote(h.id, h.block); });
    grid->addWidget(tile, i / columns, i % columns);
    ++i;
  }
}
void MainWindow::showNote(Id id, Id focus) {
  cancelRanking(false);
  if (!flush()) return;
  if (id && !focus) {
    auto all = repo.list();
    if (!repo.error.isEmpty()) {
      error(repo.error);
      return;
    }
    for (auto& n : all)
      if (n->root.id != id && n->find(id)) {
        focus = id;
        id = n->root.id;
        break;
      }
  }
  QSignalBlocker lock(&controller.history);
  if (!controller.open(id)) {
    error(repo.error);
    return;
  }
  for (auto* b : canvas->findChildren<QPushButton*>()) {
    auto icon = b->property("lucide").toString();
    if (icon == "undo-2" || icon == "redo-2") b->setEnabled(false);
  }
  findBar->hide();
  findText->clear();
  title->setText(service.note->root.title);

  refreshTags();
  pages->setCurrentWidget(canvas);
  buildCells(focus);
  scroll->verticalScrollBar()->setValue(0);
  if (!id) title->setFocus();
}
void MainWindow::jump(Id id) {
  QTimer::singleShot(0, this, [this, id] {
    if (auto* e = editors.value(id)) {
      e->setFocus();
      auto matches = e->extraSelections();
      if (!matches.empty()) {
        auto cursor = matches.first().cursor;
        for (auto& mark : matches)
          if (mark.cursor.position() < cursor.position()) cursor = mark.cursor;
        auto point = e->viewport()->mapTo(scroll->widget(),
                                          e->cursorRect(cursor).center());
        scroll->ensureVisible(point.x(), point.y(), 10, 80);
      } else
        scroll->ensureWidgetVisible(e, 10, 60);
    } else if (auto* row = rows.value(id)) {
      scroll->ensureWidgetVisible(row, 10, 60);
    }
  });
}
void MainWindow::buildCells(Id focus) {
  toolbarEditor.clear();
  toolbarHost->hide();
  if (auto* bar = toolbarHost->findChild<QFrame*>("blocknoteStyles"))
    bar->setObjectName({});
  clearLayout(toolbarHost->layout());
  for (auto* e : editors) e->disconnect(this);
  editors.clear();
  rows.clear();
  order.clear();

  counts.clear();
  clearLayout(cells);
  clearLayout(outline);
  append(service.note->root, 0);
  auto* end = new QWidget;
  auto* line = new QHBoxLayout(end);
  line->addStretch();
  for (auto kind : {Kind::Text, Kind::Code}) {
    auto* b = button(kind == Kind::Text ? "Текст" : "Код", "soft");
    decorate(b, kind == Kind::Text ? "plus" : "code", b->text());
    line->addWidget(b);
    connect(b, &QPushButton::clicked, this, [this, kind] {
      auto& r = service.note->root;
      add(r.id, int(r.children.size()), kind);
    });
  }
  line->addStretch();
  cells->addWidget(end);
  if (findBar->isVisible()) findInNote(0);
  if (focus) jump(focus);
}
void MainWindow::append(CompositeBlock& group, int depth) {
  for (auto& ptr : group.children) {
    auto& b = *ptr;
    Id id = b.id;
    if (auto* nested = dynamic_cast<CompositeBlock*>(&b)) {
      {
        auto* header = new QWidget;
        auto* groupLine = new QHBoxLayout(header);
        groupLine->setContentsMargins(std::min(depth, 6) * 22 + 10, 0, 0, 0);
        enableMove(header, groupLine, id);
        groupLine->addWidget(label("Вложенные блоки", "muted"));
        groupLine->addStretch();
        auto* inner = button("＋ Текст");
        groupLine->addWidget(inner);
        connect(inner, &QPushButton::clicked, this, [this, id] {
          auto* g = dynamic_cast<CompositeBlock*>(service.note->find(id));
          if (g) add(id, int(g->children.size()), Kind::Text);
        });
        auto* actions = iconButton("ellipsis", "Действия с блоком");
        groupLine->addWidget(actions);
        connect(actions, &QPushButton::clicked, this,
                [this, id, actions] { menu(id, actions); });
        cells->addWidget(header);
        append(*nested, depth + 1);
      }
      continue;
    }
    auto* row = new QFrame;
    row->setObjectName("row");
    auto* l = new QHBoxLayout(row);
    l->setContentsMargins(std::min(depth, 6) * 22, 6, 6, 6);
    l->setSpacing(4);
    enableMove(row, l, id);
    order.append(id);
    auto* plus = iconButton("plus", "Добавить текст ниже");
    plus->setToolTip("Добавить текст ниже");
    l->addWidget(plus, 0, Qt::AlignTop);
    auto* body = new QVBoxLayout;
    l->addLayout(body, 1);

    if (auto* code = dynamic_cast<CodeBlock*>(&b)) {
      auto* h = new QHBoxLayout;
      auto* language = button(code->language, "language");
      decorate(language, "code", "Язык кода");
      auto* languages = new QMenu(language);
      languages->setObjectName("languages");
      styleMenu(languages);
      languages->setMinimumWidth(164);
      auto* choices = new QActionGroup(languages);
      for (QString name : {"C++", "Python"}) {
        auto* option = languages->addAction(name);
        choices->addAction(option);
        option->setCheckable(true);
        option->setChecked(name == code->language);
      }
      language->setMenu(languages);
      h->addWidget(language);
      h->addStretch();
      connect(choices, &QActionGroup::triggered, language,
              [this, id, language](QAction* option) {
                auto* current =
                    dynamic_cast<CodeBlock*>(service.note->find(id));
                auto* editor = editors.value(id);
                if (!current || !editor) return;
                if (current->language != option->text()) {
                  current->language = option->text();
                  language->setText(current->language);
                  editor->setLanguage(current->language);
                  changed();
                }
                editor->setFocus();
              });
      counts[id] = label("", "muted");
      h->addWidget(counts[id]);
      refreshLineCount(id);
      auto* copy = iconButton("copy", "Копировать код");
      h->addWidget(copy);
      connect(copy, &QPushButton::clicked, this, [this, id] {
        QApplication::clipboard()->setText(editors[id]->toPlainText());
      });
      body->addLayout(h);
    }
    row->setProperty("code", b.kind() == Kind::Code);
    auto* editor = new NotesEditor(b, row, path + "/attachments");
    editor->setToolbarHost(toolbarHost);
    connect(editor, &NotesEditor::toolbarRequested, this,
            [this, editor](bool visible) {
              toolbarEditor = visible ? editor : nullptr;
              positionToolbar();
              if (visible)
                QTimer::singleShot(0, this, &MainWindow::positionToolbar);
            });
    connect(editor, &QTextEdit::cursorPositionChanged, this,
            &MainWindow::positionToolbar);
    connect(editor, &QTextEdit::selectionChanged, this,
            &MainWindow::positionToolbar);
    editors[id] = editor;
    setEditorFont(editor);
    editor->highlightMatches(findBar->isVisible() ? findText->text()
                                                  : query->text());
    connect(editor, &NotesEditor::slashRequested, this,
            [this, id] { slash(id); });
    body->addWidget(editor);
    auto* more = iconButton("ellipsis", "Действия с блоком");
    more->setToolTip("Действия с блоком");
    l->addWidget(more, 0, Qt::AlignTop);
    cells->addWidget(row);
    auto* nav = button("");
    nav->setStyleSheet("text-align:left");
    nav->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    outline->addWidget(nav);
    auto update = [nav, editor] {
      auto name = editor->toPlainText().simplified();
      nav->setText(name.isEmpty() ? "Пустой блок"
                                  : nav->fontMetrics()
                                        .elidedText(name, Qt::ElideRight, 151)
                                        .replace("&", "&&"));
    };
    update();
    connect(nav, &QPushButton::clicked, this, [this, id] { jump(id); });
    connect(editor, &NotesEditor::activated, this, [this, row] {
      for (auto* other : scroll->findChildren<QFrame*>("row")) {
        if (other->property("active").toBool() != (other == row)) {
          other->setProperty("active", other == row);
          other->style()->unpolish(other);
          other->style()->polish(other);
          other->update();
        }
      }
    });
    connect(editor, &NotesEditor::edited, this,
            [this, update](Id key, QString value) {
              if (service.update(key, value)) {
                changed();
                update();
                refreshLineCount(key);
                if (findBar->isVisible())
                  findInNote(0);
                else if (!query->text().isEmpty())
                  editors[key]->highlightMatches(query->text());
              }
            });
    connect(editor, &NotesEditor::follow, this,
            [this](Id target) { showNote(target); });
    connect(editor, &NotesEditor::linkRequested, this,
            [this, editor] { link(editor); });
    auto below = [this, id] {
      auto& n = *service.note;
      add(n.parent(id)->id, n.index(id) + 1, Kind::Text);
    };
    connect(editor, &NotesEditor::insertBelow, this, below);
    connect(plus, &QPushButton::clicked, this, below);
    connect(more, &QPushButton::clicked, this,
            [this, id, more] { menu(id, more); });
  }
}
void MainWindow::refreshLineCount(Id id) {
  auto* count = counts.value(id);
  if (!count) return;
  QString key = "org.blocknote.lines.lines";
  if (!plugins.context.actions().contains(key)) {
    count->hide();
    return;
  }
  auto result = controller.runAction(key, id);
  count->setText(result.ok ? result.message : "Ошибка подсчёта");
  count->setToolTip(
      result.ok
          ? "Пустые строки учитываются. Последний перенос не добавляет строку."
          : result.message);
  count->show();
}
void MainWindow::add(Id parent, int pos, Kind kind) {
  Id id = repo.nextId();
  Ptr node;
  if (kind == Kind::Text)
    node = std::make_unique<TextBlock>(id);
  else
    node = std::make_unique<CodeBlock>(id);
  controller.apply(
      new InsertCommand(*service.note, parent, pos, std::move(node)));
  jump(id);
}
void MainWindow::menu(Id id, QWidget* anchor) {
  auto& n = *service.note;
  auto* p = n.parent(id);
  if (!p) return;
  int i = n.index(id);
  QMenu m;
  styleMenu(&m);
  auto* text = m.addAction(lucide("plus"), "Текст ниже");
  auto* code = m.addAction(lucide("code"), "Код ниже");
  m.addSeparator();
  auto* nested =
      m.addAction(lucide("chevron-right"), "Добавить вложенный блок");
  auto* up = m.addAction(lucide("chevron-up"), "Переместить выше");
  up->setEnabled(i > 0);
  auto* down = m.addAction(lucide("chevron-down"), "Переместить ниже");
  down->setEnabled(i + 1 < int(p->children.size()));
  auto* out = m.addAction(lucide("arrow-left"), "На уровень выше");
  out->setEnabled(p != &n.root);
  QMap<QAction*, QString> actions;
  auto registry = plugins.context.actions();
  for (auto it = registry.begin(); it != registry.end(); ++it)
    if (it->kind == n.find(id)->kind()) {
      if (actions.isEmpty()) m.addSeparator();
      actions.insert(m.addAction(lucide("puzzle"), it->label), it.key());
    }
  m.addSeparator();
  auto* del = m.addAction(lucide("trash-2"), "Удалить блок");
  auto* a = m.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
  if (!a) return;
  if (a == text || a == code)
    add(p->id, i + 1, a == text ? Kind::Text : Kind::Code);
  else if (a == up || a == down)
    controller.apply(new MoveCommand(n, id, p->id, i + (a == up ? -1 : 1)));
  else if (a == out)
    controller.apply(
        new MoveCommand(n, id, n.parent(p->id)->id, n.index(p->id) + 1));
  else if (a == del)
    controller.apply(new DeleteCommand(n, id));
  else if (a == nested) {
    auto& history = controller.history;
    history.beginMacro("Вложить блок");
    Id gid = repo.nextId();
    controller.apply(
        new InsertCommand(n, p->id, i, std::make_unique<CompositeBlock>(gid)));
    controller.apply(new MoveCommand(n, id, gid, 0));
    add(gid, 1, Kind::Text);
    history.endMacro();
  } else if (actions.contains(a)) {
    auto result = controller.runAction(actions[a], id);
    QMessageBox::information(this, result.ok ? a->text() : "Ошибка плагина",
                             result.message);
  }
}
void MainWindow::link(NotesEditor* editor) {
  QStringList names;
  QVector<Id> ids;
  for (auto& n : repo.list())
    if (n->root.id != service.note->root.id) {
      names << display(n->root.title) + " · " + QString::number(n->root.id);
      ids << n->root.id;
    }
  if (names.isEmpty()) {
    error("Создайте ещё одну заметку для ссылки.");
    return;
  }
  bool ok = false;
  auto name = QInputDialog::getItem(this, "Внутренняя ссылка", "Заметка", names,
                                    0, false, &ok);
  if (ok)
    editor->insertLink(ids[names.indexOf(name)], name.section(" · ", 0, -2));
}
}  // namespace blocknote
