#include <QEventLoop>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QLocale>
#include <QSignalBlocker>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include "blocknote/MainWindow.hpp"

namespace blocknote {
void PluginManagerView::configure(const PluginInfo& info) {
  const auto adapter = manager.retainAdapter(info.id);
  if (!adapter) return;

  QDialog dialog(this);
  dialog.setWindowTitle(info.name);
  dialog.setWindowModality(Qt::ApplicationModal);
  dialog.setMinimumWidth(460);
  QVBoxLayout layout(&dialog);
  layout.setContentsMargins(24, 24, 24, 24);
  layout.setSpacing(12);

  auto* title = new QLabel("Модель смыслового поиска");
  title->setObjectName("strong");
  layout.addWidget(title);
  auto* models = new QComboBox;
  models->setAccessibleName(title->text());
  layout.addWidget(models);

  auto* modelStatus = new QLabel;
  modelStatus->setObjectName("muted");
  modelStatus->setWordWrap(true);
  modelStatus->setTextFormat(Qt::PlainText);
  layout.addWidget(modelStatus);

  auto* modelButtons = new QHBoxLayout;
  auto* useModel = new QPushButton("Выбрать модель");
  useModel->setObjectName("primary");
  auto* install = new QPushButton("Добавить с диска…");
  modelButtons->addWidget(useModel);
  modelButtons->addWidget(install);
  modelButtons->addStretch();
  layout.addLayout(modelButtons);
  layout.addSpacing(8);

  auto* index = new QLabel;
  index->setWordWrap(true);
  index->setTextFormat(Qt::PlainText);
  layout.addWidget(index);
  auto* rebuild = new QPushButton("Сбросить индекс");
  rebuild->setToolTip("Индекс построится при следующем смысловом поиске");
  layout.addWidget(rebuild, 0, Qt::AlignLeft);

  auto* progress = new QProgressBar;
  progress->setRange(0, 0);
  progress->setTextVisible(false);
  layout.addWidget(progress);
  auto* message = new QLabel;
  message->setWordWrap(true);
  message->setTextFormat(Qt::PlainText);
  layout.addWidget(message);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
  auto* cancel =
      buttons->addButton("Отменить запрос", QDialogButtonBox::ActionRole);
  layout.addWidget(buttons);

  QFutureWatcher<QJsonObject> watcher;
  QTimer cancellation;
  cancellation.setInterval(40);
  QString active;
  bool busy = false;
  bool indexAvailable = false;
  const int kindRole = Qt::UserRole + 1;
  const int readyRole = Qt::UserRole + 2;

  auto updateControls = [&] {
    const auto model = models->currentData().toString();
    const auto kind = models->currentData(kindRole).toString();
    const bool ready = models->currentData(readyRole).toBool();
    const bool selected = !model.isEmpty();
    models->setEnabled(!busy && models->count() > 0);
    useModel->setEnabled(!busy && ready && model != active);
    install->setEnabled(!busy && (kind == "directory" || kind == "file"));
    rebuild->setEnabled(!busy && indexAvailable);
    progress->setVisible(busy);
    cancel->setVisible(busy);
    cancel->setEnabled(!cancellation.isActive());
    modelStatus->setVisible(selected);
    if (selected) {
      if (!ready)
        modelStatus->setText("Файлы модели не добавлены");
      else if (model == active)
        modelStatus->setText("Активная модель");
      else
        modelStatus->setText("Модель готова к использованию");
    }
  };
  auto run = [&](QString method, QJsonObject params, QString pending) {
    busy = true;
    message->setText(pending);
    message->show();
    updateControls();
    watcher.setFuture(QtConcurrent::run([adapter, method, params] {
      const auto timeout = method == "selectModel" ? 180000 : 30000;
      return adapter->request(method, params, timeout);
    }));
  };
  auto beginCancel = [&] {
    adapter->cancel();
    cancellation.start();
    message->setText("Отмена запроса…");
    updateControls();
  };

  connect(&cancellation, &QTimer::timeout, &dialog,
          [adapter] { adapter->cancel(); });
  connect(cancel, &QPushButton::clicked, &dialog, beginCancel);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  connect(models, &QComboBox::currentIndexChanged, &dialog, updateControls);
  connect(&watcher, &QFutureWatcher<QJsonObject>::finished, &dialog, [&] {
    busy = false;
    cancellation.stop();
    const auto status = watcher.result();
    const auto error = status["error"].toString();
    message->setText(error);
    message->setVisible(!error.isEmpty());
    if (error.isEmpty()) {
      QSignalBlocker blocker(models);
      active = status["model"].toString();
      models->clear();
      for (const auto& value : status["models"].toArray()) {
        const auto item = value.toObject();
        const auto id = item["id"].toString();
        if (id.isEmpty()) continue;
        models->addItem(item["name"].toString(id), id);
        models->setItemData(models->count() - 1, item["kind"].toString(),
                            kindRole);
        models->setItemData(models->count() - 1, item["ready"].toBool(),
                            readyRole);
      }
      const int current = models->findData(active);
      if (current >= 0) models->setCurrentIndex(current);
      const auto count = status["count"].toInteger();
      const auto bytes = status["bytes"].toInteger();
      const QLocale locale;
      index->setText(
          QString("Блоки в индексе · %1\nРазмер индекса · %2")
              .arg(locale.toString(count), locale.formattedDataSize(bytes)));
      indexAvailable = !active.isEmpty();
    }
    updateControls();
  });

  connect(useModel, &QPushButton::clicked, &dialog, [&] {
    run("selectModel", {{"model", models->currentData().toString()}},
        "Переключение модели…");
  });
  connect(install, &QPushButton::clicked, &dialog, [&] {
    const auto id = models->currentData().toString();
    const auto kind = models->currentData(kindRole).toString();
    const auto path =
        kind == "directory"
            ? QFileDialog::getExistingDirectory(&dialog, "Каталог модели")
            : QFileDialog::getOpenFileName(&dialog, "Файл модели", {},
                                           "Модели GGUF (*.gguf)");
    if (!path.isEmpty()) {
      run("selectModel",
          {{"model", id}, {"path", QFileInfo(path).absoluteFilePath()}},
          "Добавление модели…");
    }
  });
  connect(rebuild, &QPushButton::clicked, &dialog,
          [&] { run("rebuild", {}, "Сброс индекса…"); });

  run("status", {}, "Чтение настроек…");
  dialog.exec();
  if (watcher.isRunning()) {
    beginCancel();
    QEventLoop wait;
    connect(&watcher, &QFutureWatcher<QJsonObject>::finished, &wait,
            &QEventLoop::quit);
    if (!watcher.isFinished()) wait.exec();
  }
}
}  // namespace blocknote
