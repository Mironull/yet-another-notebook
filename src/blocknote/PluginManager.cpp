#include "blocknote/PluginManager.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QSet>
#include <utility>

namespace blocknote {
namespace {
const QString kEnabled = "Включён";
const QString kDisabled = "Выключен";
const QString kError = "Ошибка";
const QString kIncompatible = "Несовместим";

QString settingsKey(const QString& id) {
  return "enabled/" + QString::fromLatin1(id.toUtf8().toHex());
}

PluginInfo readInfo(const QFileInfo& file) {
  PluginInfo info;
  info.path = file.absoluteFilePath();
  QPluginLoader reader(info.path);
  const QJsonObject metadata = reader.metaData();
  const auto data = metadata.value("MetaData").toObject();
  info.id = data.value("id").toString().trimmed();
  info.name = data.value("name").toString().trimmed();
  info.version = data.value("version").toString().trimmed();
  info.apiVersion = data.value("apiVersion").toInt();
  info.state = kDisabled;
  if (metadata.isEmpty()) {
    info.state = kError;
    info.error = reader.errorString();
  } else if (metadata.value("IID").toString() != BLOCKNOTE_IID ||
             info.apiVersion != 1) {
    info.state = kIncompatible;
    info.error = "Нужен интерфейс плагина версии 1";
  } else if (info.id.isEmpty() || info.name.isEmpty() ||
             info.version.isEmpty()) {
    info.state = kError;
    info.error = "Не указаны ID, название или версия модуля";
  }
  if (info.name.isEmpty()) info.name = file.fileName();
  if (info.version.isEmpty()) info.version = "—";
  return info;
}

void stopPlugin(IPlugin* plugin) {
  try {
    plugin->shutdown();
  } catch (...) {
    qWarning("Ошибка при остановке плагина Yet Another Notebook");
  }
}
}  // namespace

bool PluginContext::registerAction(QString localId, QString label, Kind kind) {
  const QString key = owner_ + "." + localId;
  if (!plugin_ || localId.trimmed().isEmpty() || label.trimmed().isEmpty() ||
      actions_.contains(key)) {
    failed_ = true;
    return false;
  }
  actions_.insert(key, Action{owner_, localId, label, kind, plugin_});
  return true;
}

void PluginContext::removeOwner(QString owner) {
  for (auto it = actions_.begin(); it != actions_.end();) {
    if (it->owner == owner) {
      it = actions_.erase(it);
    } else {
      ++it;
    }
  }
}

ActionResult PluginContext::invoke(QString key, const Snapshot& block) {
  const auto it = actions_.constFind(key);
  if (it == actions_.cend() || it->kind != block.kind) {
    return {false, "Действие недоступно для этого блока"};
  }
  try {
    return it->plugin->invoke(it->localId, block);
  } catch (...) {
    return {false, "Ошибка выполнения действия плагина"};
  }
}

PluginManager::~PluginManager() {
  for (const auto& id : active_.keys()) {
    context.removeOwner(id);
    stopPlugin(active_.take(id));
  }
}

ISearchPlugin* PluginManager::searchProvider() const {
  for (auto it = active_.cbegin(); it != active_.cend(); ++it)
    if (auto* provider =
            qobject_cast<ISearchPlugin*>(loaders_.value(it.key())->instance()))
      return provider;
  return nullptr;
}

void PluginManager::scan(QString directory) {
  items_.clear();
  QMap<QString, int> counts;
  const QDir folder(directory);
  if (!directory.isEmpty() && folder.exists()) {
    const auto files =
        folder.entryInfoList({"*.dylib", "*.so"}, QDir::Files, QDir::Name);
    for (const auto& file : files) {
      items_.append(readInfo(file));
      ++counts[items_.last().id];
    }
  }

  auto bundled =
      qApp ? QCoreApplication::applicationDirPath() + "/../Resources/semantic"
           : QString();
  if (qApp && qApp->property("semanticModel").isValid())
    bundled =
        QFileInfo(qApp->property("semanticModel").toString()).absolutePath();
  const QFileInfo module(bundled + "/libsemantic_search.so");
  if (!bundled.isEmpty() && module.isFile()) {
    items_.append(readInfo(module));
    ++counts[items_.last().id];
  }
  // Проверяем все ID до загрузки первого модуля.
  QSet<QString> available;
  for (auto& info : items_) {
    if (!info.id.isEmpty() && counts.value(info.id) > 1) {
      info.state = kError;
      info.error = "Повторяется ID " + info.id + " — " + info.path;
    }
    if (info.state != kDisabled) continue;
    if (loaders_.contains(info.id) &&
        QFileInfo(loaders_.value(info.id)->fileName()).canonicalFilePath() !=
            QFileInfo(info.path).canonicalFilePath()) {
      info.state = kError;
      info.error = "Файл модуля изменился. Перезапустите приложение";
      continue;
    }
    available.insert(info.id);
    if (active_.contains(info.id)) info.state = kEnabled;
  }
  for (const auto& id : active_.keys()) {
    if (!available.contains(id)) {
      context.removeOwner(id);
      stopPlugin(active_.take(id));
    }
  }
  for (const auto& info : std::as_const(items_)) {
    if (info.state == kDisabled &&
        settings_.value(settingsKey(info.id), false).toBool()) {
      enable(info.id);
    }
  }
}

bool PluginManager::enable(QString id) {
  if (active_.contains(id)) return true;
  for (auto& info : items_) {
    if (info.id != id || info.state != kDisabled) continue;
    auto loader = loaders_.value(id);
    if (!loader) loader = std::make_shared<QPluginLoader>(info.path);
    QObject* instance = loader->instance();
    auto* plugin = qobject_cast<IPlugin*>(instance);
    if (!plugin) {
      info.state = kError;
      info.error = instance ? QString("Модуль не реализует IPlugin")
                            : loader->errorString();
      return false;
    }
    loaders_.insert(id, loader);
    if (info.id == "org.blocknote.semantic") {
      auto folder = QFileInfo(info.path).absoluteDir();
      for (auto file : {"model.gguf", "tokenizer.json"}) {
        if (!QFileInfo(folder.filePath(file)).isReadable()) {
          info.state = kError;
          info.error =
              QString("Отсутствует файл модели %1. Переустановите приложение.")
                  .arg(file);
          return false;
        }
      }
    }

    // Публикуем новый набор действий только после успешной регистрации.
    PluginContext pending;
    pending.actions_ = context.actions_;
    pending.owner_ = id;
    pending.plugin_ = plugin;
    bool initialized = false;
    try {
      initialized = plugin->initialize(pending);
    } catch (...) {
      info.error = "Исключение при инициализации";
    }
    if (!initialized || pending.failed_) {
      stopPlugin(plugin);
      info.state = kError;
      if (info.error.isEmpty()) {
        info.error = pending.failed_ ? "Некорректное или повторное действие"
                                     : "Модуль не удалось инициализировать";
      }
      return false;
    }
    context.actions_ = pending.actions_;
    active_.insert(id, plugin);
    info.state = kEnabled;
    settings_.setValue(settingsKey(id), true);
    settings_.sync();
    return true;
  }
  return false;
}

bool PluginManager::disable(QString id) {
  for (auto& info : items_) {
    if (info.id != id || !info.error.isEmpty()) continue;
    context.removeOwner(id);
    if (auto* plugin = active_.take(id)) stopPlugin(plugin);
    info.state = kDisabled;
    settings_.setValue(settingsKey(id), false);
    settings_.sync();
    return true;
  }
  return false;
}
}  // namespace blocknote
