#include "blocknote/Icons.hpp"
#include "blocknote/MainWindow.hpp"
namespace blocknote {
void MainWindow::setupLibraryControls(QHBoxLayout* line, QVBoxLayout* layout) {
  auto* pick = new QPushButton("Теги");
  pick->setObjectName("filterTags");
  pick->setIcon(lucide("chevron-down"));
  pick->setMinimumHeight(36);
  line->addWidget(pick);
  connect(pick, &QPushButton::clicked, this,
          [this, pick] { showPicker(pick, TagPicker::Mode::Filter); });
  dateOrder = QSettings(path + "/ui.ini", QSettings::IniFormat)
                      .value("oldestFirst", false)
                      .toBool()
                  ? LibraryOrder::Oldest
                  : LibraryOrder::Newest;
  sortButton = new QPushButton;
  sortButton->setObjectName("libraryOrder");
  sortButton->setMinimumHeight(36);
  sortButton->setIcon(lucide("chevron-down"));
  sortButton->setToolTip("Сортировка по дате изменения или сходству");
  line->addWidget(sortButton);
  auto* menu = new QMenu(sortButton);
  styleMenu(menu);
  sortButton->setMenu(menu);
  auto* similarity = menu->addAction("По сходству");
  menu->addAction("Сначала новые");
  auto* oldest = menu->addAction("Сначала старые");
  connect(menu, &QMenu::aboutToShow, this, [this, similarity, menu] {
    similarity->setVisible(hasRanking);
    for (auto* a : menu->actions()) {
      a->setCheckable(true);
      a->setChecked(a->text() == sortButton->text());
    }
  });
  connect(menu, &QMenu::triggered, this,
          [this, oldest, similarity](QAction* action) {
            bySimilarity = !hasRanking || action == similarity;
            if (action != similarity) {
              dateOrder = action == oldest ? LibraryOrder::Oldest
                                           : LibraryOrder::Newest;
              QSettings(path + "/ui.ini", QSettings::IniFormat)
                  .setValue("oldestFirst", action == oldest);
            }
            drawCards();
            cards->verticalScrollBar()->setValue(0);
          });
  activeFilters = new QWidget(layout->parentWidget());
  auto* row = new QHBoxLayout(activeFilters);
  row->setContentsMargins(0, 0, 0, 0);
  auto* area = new QScrollArea;
  area->setFrameShape(QFrame::NoFrame);
  area->setFixedHeight(42);
  area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* holder = new QWidget;
  filtersRow = new QHBoxLayout(holder);
  filtersRow->setContentsMargins(0, 0, 0, 0);
  filtersRow->setSizeConstraint(QLayout::SetFixedSize);
  area->setWidget(holder);
  area->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  row->addWidget(area, 1);
  auto* reset = new QPushButton("Сбросить");
  row->addWidget(reset);
  connect(reset, &QPushButton::clicked, this, [this] {
    tagFilter.clear();
    renderLibrary();
  });
  activeFilters->hide();
}
void MainWindow::refreshFilters() {
  while (auto* item = filtersRow->takeAt(0)) {
    item->widget()->hide();
    item->widget()->deleteLater();
    delete item;
  }
  for (auto tag : catalog)
    if (tagFilter.contains(tag.id)) {
      auto* b = new QPushButton(QString(tag.name).replace("&", "&&") + "  ×");
      b->setStyleSheet(tagStyle(tag.color));
      b->setAccessibleName("Снять фильтр " + tag.name);
      filtersRow->addWidget(b);
      connect(b, &QPushButton::clicked, this, [this, id = tag.id] {
        tagFilter.remove(id);
        renderLibrary();
      });
    }
  activeFilters->setVisible(!tagFilter.isEmpty());
}
}  // namespace blocknote
