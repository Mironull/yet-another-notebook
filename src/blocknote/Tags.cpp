#include <QRegularExpression>
#include <QStringListModel>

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
  tags->setPlaceholderText("Добавить тег");
  tags->setAccessibleName("Добавить тег");
  auto* model = new QStringListModel(tags);
  auto* completer = new QCompleter(model, tags);
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  tags->setCompleter(completer);
  connect(completer, qOverload<const QString&>(&QCompleter::activated), this,
          [this](const QString& name) {
            tags->setText(name);
            commitTags();
          });
  connect(tags, &QLineEdit::returnPressed, this, &MainWindow::commitTags);
  connect(tags, &QLineEdit::editingFinished, this, &MainWindow::commitTags);
  connect(tags, &QLineEdit::textEdited, this, [this](const QString& text) {
    if (text.contains(',')) commitTags();
  });
  chips->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
}

void MainWindow::refreshTags() {
  catalog = repo.tags();
  QStringList suggestions;
  QStringList assigned;
  if (service.note) assigned = tagNames(service.note->root.tags);
  QSet<QString> keys;
  for (const QString& name : assigned) keys.insert(name.toCaseFolded());
  for (const Tag& tag : catalog) {
    if (!keys.contains(tag.name.toCaseFolded()))
      suggestions.push_back(tag.name);
  }
  static_cast<QStringListModel*>(tags->completer()->model())
      ->setStringList(suggestions);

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

void MainWindow::commitTags() {
  if (!service.note || tags->text().isEmpty()) return;
  const QString draft = tags->text();
  tags->clear();
  QStringList names = tagNames(service.note->root.tags);
  QSet<QString> keys;
  for (const QString& name : names) keys.insert(name.toCaseFolded());
  const QStringList incoming = tagNames(draft);
  for (qsizetype i = 0; i < incoming.size(); ++i) {
    const QString& name = incoming[i];
    const QString key = name.toCaseFolded();
    if (keys.contains(key)) continue;
    if (!repo.ensureTag(name)) {
      const QString message = repo.error;
      const QSignalBlocker blocked(tags);
      tags->setText(incoming.mid(i).join(", "));
      error(message);
      break;
    }
    names.push_back(name);
    keys.insert(key);
  }
  if (names.join(", ") == service.note->root.tags) return;
  service.note->root.tags = names.join(", ");
  changed();
  refreshTags();
  refreshTabs();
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
