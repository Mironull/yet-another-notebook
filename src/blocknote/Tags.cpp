#include <QRegularExpression>

#include "blocknote/Icons.hpp"
#include "blocknote/MainWindow.hpp"

namespace blocknote {
namespace {

QStringList tagNames(const QString& text) {
  const QRegularExpression separators("[,#]");
  QStringList names;
  for (const QString& part : text.split(separators, Qt::SkipEmptyParts)) {
    const QString name = part.trimmed();
    if (!name.isEmpty()) names.push_back(name);
  }
  return names;
}

void renameInTree(Block& block, const QString& oldKey, const QString& name) {
  QStringList names = tagNames(block.tags);
  for (QString& part : names) {
    if (part.toCaseFolded() == oldKey) part = name;
  }
  block.tags = names.join(", ");
  if (block.kind() == Kind::Group) {
    for (auto& child : static_cast<CompositeBlock&>(block).children)
      renameInTree(*child, oldKey, name);
  }
}

}  // namespace

void MainWindow::setupTags() {
  picker = new TagPicker(this);
  connect(tags, &QPushButton::clicked, this,
          [this] { showPicker(tags, TagPicker::Mode::Editor); });
  connect(picker, &TagPicker::picked, this,
          [this](Id id) { pickTag(id, picker->mode(), false); });
  connect(picker, &TagPicker::createRequested, this, [this](QString name) {
    Id id = repo.ensureTag(name);
    if (!id) {
      picker->close();
      error(repo.error);
      return;
    }
    catalog = repo.tags();
    pickTag(id, picker->mode(), true);
  });
}
QSet<Id> MainWindow::selectedTags(TagPicker::Mode mode) const {
  if (mode == TagPicker::Mode::Filter) return tagFilter;
  QSet<Id> selected;
  if (mode == TagPicker::Mode::Tab) {
    for (int i = 2; i < tabs->count(); i++)
      selected.insert(tabs->tabData(i).toLongLong());
  } else if (service.note) {
    auto names = tagNames(service.note->root.tags);
    for (const auto& tag : catalog)
      if (names.contains(tag.name, Qt::CaseInsensitive))
        selected.insert(tag.id);
  }
  return selected;
}
void MainWindow::showPicker(QWidget* anchor, TagPicker::Mode mode) {
  catalog = repo.tags();
  picker->showFor(anchor, catalog, selectedTags(mode), mode);
}
void MainWindow::pickTag(Id id, TagPicker::Mode mode, bool creating) {
  if (mode == TagPicker::Mode::Tab) {
    picker->close();
    QSettings prefs(path + "/ui.ini", QSettings::IniFormat);
    auto ids = prefs.value("tabs").toStringList();
    if (!ids.contains(QString::number(id))) ids << QString::number(id);
    prefs.setValue("tabs", ids);
    filter = id;
    renderLibrary();
    return;
  }
  if (mode == TagPicker::Mode::Filter) {
    if (!creating && tagFilter.contains(id))
      tagFilter.remove(id);
    else
      tagFilter.insert(id);
    renderLibrary();
  } else if (service.note) {
    auto names = tagNames(service.note->root.tags);
    for (auto tag : catalog)
      if (tag.id == id) {
        int index = names.indexOf(tag.name, 0, Qt::CaseInsensitive);
        if (index < 0)
          names << tag.name;
        else if (!creating)
          names.removeAt(index);
        break;
      }
    service.note->root.tags = names.join(", ");
    changed();
    refreshTags();
    refreshTabs();
  }
  picker->refresh(catalog, selectedTags(mode));
}
void MainWindow::refreshTags() {
  catalog = repo.tags();
  QStringList assigned;
  if (service.note) assigned = tagNames(service.note->root.tags);
  while (auto* item = chips->takeAt(0)) {
    item->widget()->hide();
    item->widget()->deleteLater();
    delete item;
  }
  for (const QString& name : assigned) {
    const QString key = name.toCaseFolded();
    for (const Tag& tag : catalog) {
      if (tag.name.toCaseFolded() != key) continue;
      auto* chip = new QWidget(chips->parentWidget());
      auto* row = new QHBoxLayout(chip);
      row->setContentsMargins(0, 0, 0, 0);
      row->setSpacing(0);
      auto* label = new QPushButton(chip);
      label->setText(QString(tag.name).replace("&", "&&"));
      label->setToolTip("Изменить тег «" + tag.name + "» для всех заметок");
      label->setStyleSheet(tagStyle(tag.color) +
                           "border-top-right-radius:0;"
                           "border-bottom-right-radius:0;");
      auto* remove = new QPushButton("×", chip);
      remove->setToolTip("Убрать тег только с этой заметки");
      remove->setAccessibleName("Убрать тег «" + tag.name + "»");
      remove->setStyleSheet(tagStyle(tag.color) +
                            "border-top-left-radius:0;"
                            "border-bottom-left-radius:0;");
      row->addWidget(label);
      row->addWidget(remove);
      chips->addWidget(chip);
      connect(label, &QPushButton::clicked, this,
              [this, tag, label] { editTag(tag, label); });
      connect(remove, &QPushButton::clicked, this, [this, key] {
        if (!service.note) return;
        QStringList remaining;
        for (const QString& name : tagNames(service.note->root.tags)) {
          if (name.toCaseFolded() != key) remaining.push_back(name);
        }
        service.note->root.tags = remaining.join(", ");
        changed();
        refreshTags();
      });
      break;
    }
  }
}

void MainWindow::editTag(Tag tag, QWidget* anchor) {
  QMenu menu(this);
  QAction* rename = menu.addAction("Переименовать");
  QMenu* colors = menu.addMenu("Цвет");
  const QStringList names = {"Синий",   "Бирюзовый", "Фиолетовый", "Оранжевый",
                             "Розовый", "Зелёный",   "Жёлтый",     "Серый"};
  for (qsizetype i = 0; i < names.size(); ++i) {
    auto* action = colors->addAction(names[i]);
    action->setData(static_cast<int>(i));
    action->setCheckable(true);
    action->setChecked(i == tag.color);
  }
  styleMenu(&menu);
  styleMenu(colors);
  QAction* picked = menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
  if (!picked) return;
  QString name = tag.name;
  int color = tag.color;
  if (picked == rename) {
    bool ok = false;
    name = QInputDialog::getText(this, "Переименовать тег", "Имя тега",
                                 QLineEdit::Normal, name, &ok)
               .trimmed();
    if (!ok) return;
  } else {
    color = picked->data().toInt();
  }
  if (name == tag.name && color == tag.color) return;
  if (!flush()) return;
  if (!repo.editTag(tag.id, name, color)) {
    error(repo.error);
    return;
  }
  if (service.note && name != tag.name)
    renameInTree(service.note->root, tag.name.toCaseFolded(), name);
  refreshTags();
  refreshTabs();
  if (pages->currentWidget() == library) renderLibrary();
}

}  // namespace blocknote
