#include "blocknote/Icons.hpp"
#include "blocknote/MainWindow.hpp"
namespace blocknote {
namespace {
struct Palette {
  const char* bg;
  const char* text;
  const char* night;
  const char* light;
};
const Palette colors[] = {{"#e2edff", "#22589c", "#243d62", "#b4d4ff"},
                          {"#d8f1f0", "#116561", "#163e42", "#9ce4de"},
                          {"#eee7ff", "#68429c", "#40345a", "#d5bdff"},
                          {"#ffeadb", "#974317", "#533625", "#ffbf94"},
                          {"#fee5ef", "#993d60", "#522f43", "#ffc1dc"},
                          {"#e3f2db", "#39642a", "#294630", "#b6e4a8"},
                          {"#f9efcc", "#765810", "#524524", "#fbe29a"},
                          {"#e9edf2", "#4b5c72", "#364252", "#c9d2e4"}};
}  // namespace
QString tagStyle(int color) {
  const auto& c = colors[qBound(0, color, 7)];
  bool dark = qApp->property("dark").toBool();
  return QString(
             "background:%1;color:%2;border-radius:9px;padding:4px "
             "7px;font-size:13px;")
      .arg(dark ? c.night : c.bg, dark ? c.light : c.text);
}
void MainWindow::saveTabs() {
  QStringList ids;
  for (int i = 2; i < tabs->count(); ++i) ids << tabs->tabData(i).toString();
  QSettings(path + "/ui.ini", QSettings::IniFormat).setValue("tabs", ids);
}
void MainWindow::refreshTabs() {
  catalog = repo.tags();
  if (!repo.error.isEmpty()) return;
  QSettings prefs(path + "/ui.ini", QSettings::IniFormat);
  auto ids = prefs.value("tabs").toStringList();
  if (!prefs.contains("tabs") && !catalog.empty()) {
    for (auto name : {"учёба", "проекты"})
      for (auto& t : catalog)
        if (t.name.toCaseFolded() == name) ids << QString::number(t.id);
    if (!ids.isEmpty()) prefs.setValue("tabs", ids);
  }
  QSignalBlocker lock(tabs);
  QVector<Tag> items = {{0, "Все", 0}, {-1, "Закреплённые", 0}};
  for (auto id : ids)
    for (auto t : catalog)
      if (t.id == id.toLongLong()) items.append(t);
  int selected = 0;
  for (int i = 0; i < items.size(); i++) {
    auto t = items[i];
    if (i == tabs->count()) tabs->addTab("");
    tabs->setTabText(i, QString(t.name).replace("&", "&&"));
    tabs->setTabData(i, t.id);
    tabs->setTabToolTip(i, t.name);
    if (t.id == filter) selected = i;
  }
  while (tabs->count() > items.size()) tabs->removeTab(tabs->count() - 1);
  tabs->setCurrentIndex(selected);
  filter = items[selected].id;
}
void MainWindow::setupTabs(QHBoxLayout* layout) {
  tabs = new QTabBar;
  tabs->setObjectName("tagTabs");
  tabs->setDrawBase(false);
  tabs->setExpanding(false);
  tabs->setMovable(true);
  tabs->setUsesScrollButtons(true);
  tabs->setContextMenuPolicy(Qt::CustomContextMenu);
  layout->addWidget(tabs);
  auto* add = new QPushButton;
  add->setObjectName("icon");
  add->setAccessibleName("Закрепить тег");
  add->setToolTip("Добавить вкладку по тегу");
  add->setProperty("lucide", "plus");
  add->setIcon(lucide("plus"));
  add->setFixedSize(34, 34);
  layout->addWidget(add);
  layout->addStretch();
  connect(tabs, &QTabBar::currentChanged, this, [this](int index) {
    if (index < 0) return;
    filter = tabs->tabData(index).toLongLong();
    renderLibrary();
  });
  connect(tabs, &QTabBar::tabMoved, this, [this](int from, int to) {
    if (from < 2 || to < 2) {
      QSignalBlocker lock(tabs);
      tabs->moveTab(to, from);
      return;
    }
    saveTabs();
  });
  connect(add, &QPushButton::clicked, this, [this, add] {
    QMenu menu(this);
    styleMenu(&menu);
    auto* create = menu.addAction(lucide("plus"), "Создать тег…");
    menu.addSeparator();
    for (auto tag : catalog)
      menu.addAction(QString(tag.name).replace("&", "&&"))->setData(tag.id);
    auto* picked = menu.exec(add->mapToGlobal(QPoint(0, add->height())));
    if (!picked) return;
    Id id = picked->data().toLongLong();
    if (picked == create) {
      auto name = QInputDialog::getText(this, "Новая вкладка", "Название тега")
                      .trimmed();
      if (name.isEmpty()) return;
      id = repo.ensureTag(name);
      if (!id) {
        error(repo.error);
        return;
      }
    }
    QSettings prefs(path + "/ui.ini", QSettings::IniFormat);
    auto ids = prefs.value("tabs").toStringList();
    if (!ids.contains(QString::number(id))) ids << QString::number(id);
    prefs.setValue("tabs", ids);
    filter = id;
    renderLibrary();
  });
  connect(tabs, &QWidget::customContextMenuRequested, this,
          [this](QPoint point) {
            int i = tabs->tabAt(point);
            if (i < 2) return;
            Id id = tabs->tabData(i).toLongLong();
            QMenu menu(this);
            styleMenu(&menu);
            auto* edit = menu.addAction("Изменить тег…");
            auto* left = menu.addAction("Переместить влево");
            left->setEnabled(i > 2);
            auto* right = menu.addAction("Переместить вправо");
            right->setEnabled(i + 1 < tabs->count());
            menu.addSeparator();
            auto* remove = menu.addAction("Убрать вкладку");
            auto* a = menu.exec(tabs->mapToGlobal(point));
            if (a == edit) {
              for (auto tag : catalog)
                if (tag.id == id) {
                  editTag(tag, tabs);
                  return;
                }
            }
            if (a == left || a == right)
              tabs->moveTab(i, i + (a == left ? -1 : 1));
            if (a == remove) {
              QSignalBlocker lock(tabs);
              tabs->removeTab(i);
              saveTabs();
              if (filter == id) filter = 0;
              renderLibrary();
            }
          });
}
void MainWindow::cardTags(QHBoxLayout* layout, QString names) {
  auto terms = query->text().toCaseFolded().split(' ', Qt::SkipEmptyParts);
  QVector<Tag> items;
  for (auto part : names.split(',', Qt::SkipEmptyParts))
    for (auto tag : catalog)
      if (tag.name.toCaseFolded() == part.trimmed().toCaseFolded()) {
        if (terms.contains("#" + tag.name.toCaseFolded()))
          items.prepend(tag);
        else
          items.append(tag);
      }
  int budget =
      listMode ? width() - 360 : (width() - 110) / qMax(1, columns) - 196;
  int used = 0;
  for (int i = 0; i < items.size(); i++) {
    auto tag = items[i];
    auto* label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setObjectName("tagBadge");
    bool hit = terms.contains("#" + tag.name.toCaseFolded()) ||
               terms.contains(tag.name.toCaseFolded());
    label->setStyleSheet(tagStyle(tag.color) +
                         (hit ? "border:1px solid palette(link);" : ""));
    label->ensurePolished();
    int available = budget - used - (i + 1 < items.size() ? 32 : 0);
    if (i &&
        label->fontMetrics().horizontalAdvance(tag.name) + 20 > available) {
      label->setText("+" + QString::number(items.size() - i));
      label->setStyleSheet(tagStyle(7));
      layout->addWidget(label);
      break;
    }
    label->setText(label->fontMetrics().elidedText(tag.name, Qt::ElideRight,
                                                   qMax(30, available - 16)));
    used += label->sizeHint().width() + 6;
    layout->addWidget(label);
  }
  layout->addStretch();
}
}  // namespace blocknote
