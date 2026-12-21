#include "blocknote/PluginPackage.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryDir>

namespace blocknote {
namespace {
const auto kPackageEntries =
    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

bool isPackageDirectory(const QFileInfo& folder) {
  return folder.suffix() == "yanplugin" && folder.isDir() &&
         !folder.isSymbolicLink();
}

bool isRegular(const QFileInfo& entry) {
  return !entry.isSymbolicLink() && (entry.isDir() || entry.isFile()) &&
         entry.isReadable();
}

QString entryError(const QFileInfo& entry) {
  return "Недопустимый или недоступный файл пакета: " + entry.fileName();
}
}  // namespace

PluginInfo PluginPackage::inspect(QString folder) {
  const QFileInfo package(QDir::cleanPath(folder));
  PluginInfo info;
  info.folder = package.absoluteFilePath();
  info.name = package.fileName();
  info.state = "Ошибка";
  if (!isPackageDirectory(package) || !package.isReadable()) {
    info.error = "Нужна доступная папка .yanplugin без символической ссылки";
    return info;
  }

  QDirIterator files(info.folder, kPackageEntries,
                     QDirIterator::Subdirectories);
  while (files.hasNext()) {
    files.next();
    if (!isRegular(files.fileInfo())) {
      info.error = entryError(files.fileInfo());
      return info;
    }
  }

  const QDir directory(info.folder);
  QFile manifest(directory.filePath("manifest.json"));
  if (!QFileInfo(manifest).isFile() || !manifest.open(QIODevice::ReadOnly)) {
    info.error = "Не удалось открыть manifest.json";
    return info;
  }
  const auto document = QJsonDocument::fromJson(manifest.readAll());
  if (!document.isObject()) {
    info.error = "В manifest.json нужен корректный объект JSON";
    return info;
  }

  const auto data = document.object();
  const auto name = data.value("name").toString().trimmed();
  const auto id = data.value("id").toString();
  const auto entrypoint = data.value("entrypoint").toString();
  info.type = data.value("type").toString();
  info.version = data.value("version").toString().trimmed();
  info.author = data.value("author").toString().trimmed();
  info.description = data.value("description").toString().trimmed();
  info.apiVersion = data.value("apiVersion").toInt();
  const QRegularExpression idPattern("\\A[A-Za-z0-9][A-Za-z0-9._-]*\\z");
  if (!idPattern.match(id).hasMatch() || name.isEmpty() ||
      info.version.isEmpty() || info.author.isEmpty() ||
      info.description.isEmpty()) {
    info.error = "Нужны корректный ID, название, версия, автор и описание";
    return info;
  }
  info.id = id;
  info.name = name;
  if (info.apiVersion != 1) {
    info.error = "Поддерживается только API плагинов версии 1";
    return info;
  }
  const auto platforms = data.value("platforms").toArray();
  if (!platforms.contains("macos-arm64") ||
      QSysInfo::kernelType() != "darwin" ||
      QSysInfo::buildCpuArchitecture() != "arm64") {
    info.error = "Пакет должен поддерживать macOS на arm64";
    return info;
  }
  const auto suffix = QFileInfo(entrypoint).suffix();
  if (info.type == "python") {
    if (suffix != "py" ||
        !data.value("capabilities").toArray().contains("search")) {
      info.error = "Для Python-пакета нужны файл .py и возможность search";
      return info;
    }
  } else if (info.type == "native") {
    if (suffix != "so" && suffix != "dylib") {
      info.error = "Для нативного пакета нужен файл .so или .dylib";
      return info;
    }
  } else {
    info.error = "Неизвестный тип плагина";
    return info;
  }

  if (entrypoint.contains('/') || entrypoint.contains('\\') ||
      entrypoint.contains(QChar::Null) || entrypoint.contains(':')) {
    info.error = "Точка входа должна быть именем файла в корне пакета";
    return info;
  }
  const QFileInfo entry(directory.absoluteFilePath(entrypoint));
  if (!entry.isFile() || !isRegular(entry)) {
    info.error = "Файл точки входа отсутствует или недоступен";
    return info;
  }
  info.path = entry.absoluteFilePath();
  if (info.type == "native") {
    const auto metadata = QPluginLoader(info.path).metaData();
    const auto nativeData = metadata.value("MetaData").toObject();
    if (metadata.value("IID").toString() != BLOCKNOTE_IID ||
        nativeData.value("id").toString() != info.id ||
        nativeData.value("apiVersion").toInt() != info.apiVersion) {
      info.error = "Метаданные Qt не соответствуют манифесту или интерфейсу";
      return info;
    }
  }
  info.state = "Выключен";
  return info;
}

QString PluginPackage::install(QString source, QString pluginsDir) {
  const auto sourceInfo = inspect(source);
  if (!sourceInfo.error.isEmpty()) return sourceInfo.error;
  if (pluginsDir.trimmed().isEmpty()) return "Не задан каталог установки";
  const QDir target(pluginsDir);
  const QDir original(sourceInfo.folder);
  if (target.absolutePath().startsWith(original.absolutePath() + '/') ||
      target.absolutePath() == original.absolutePath()) {
    return "Каталог установки расположен внутри исходного пакета";
  }
  if (QFileInfo(target.absolutePath()).isSymbolicLink() ||
      !QDir().mkpath(target.absolutePath())) {
    return "Не удалось открыть каталог установки пакетов";
  }

  if (target.canonicalPath().startsWith(original.canonicalPath() + '/') ||
      target.canonicalPath() == original.canonicalPath()) {
    return "Каталог установки расположен внутри исходного пакета";
  }
  QLockFile lock(target.absoluteFilePath(".package-install.lock"));
  if (!lock.tryLock()) return "Каталог пакетов занят другой операцией";

  const auto packageName = QFileInfo(sourceInfo.folder).fileName();
  const auto destination = target.absoluteFilePath(packageName);
  const QFileInfo installed(destination);
  if (installed.exists() || installed.isSymbolicLink()) {
    return "Папка пакета с таким именем уже установлена";
  }

  QTemporaryDir staging(target.absoluteFilePath(".install-XXXXXX"));
  if (!staging.isValid()) return "Не удалось создать временную папку установки";
  const QDir copy(staging.filePath(packageName));
  if (!QDir().mkpath(copy.absolutePath())) {
    return "Не удалось создать копию пакета";
  }
  QDirIterator entries(original.absolutePath(), kPackageEntries,
                       QDirIterator::Subdirectories);
  while (entries.hasNext()) {
    entries.next();
    const auto entry = entries.fileInfo();
    if (!isRegular(entry)) return entryError(entry);
    const auto copyPath = copy.absoluteFilePath(
        original.relativeFilePath(entry.absoluteFilePath()));
    if (entry.isDir()) {
      if (!QDir().mkpath(copyPath)) return entryError(entry);
    } else if (!QFile::copy(entry.absoluteFilePath(), copyPath)) {
      return entryError(entry);
    }
  }

  const auto staged = inspect(copy.absolutePath());
  if (!staged.error.isEmpty()) return staged.error;
  for (const auto& entry : target.entryInfoList(kPackageEntries)) {
    QString existingId;
    if (isPackageDirectory(entry)) {
      existingId = inspect(entry.absoluteFilePath()).id;
    } else if (entry.isFile() && !entry.isSymbolicLink() &&
               (entry.suffix() == "so" || entry.suffix() == "dylib")) {
      const auto metadata = QPluginLoader(entry.absoluteFilePath()).metaData();
      existingId = metadata.value("MetaData").toObject().value("id").toString();
    }
    if (existingId == staged.id) return "Плагин с таким ID уже установлен";
  }
  if (!QDir().rename(copy.absolutePath(), destination)) {
    return "Не удалось переместить пакет в каталог установки";
  }
  return {};
}

QString PluginPackage::remove(QString folder, QString pluginsDir) {
  if (folder.trimmed().isEmpty() || pluginsDir.trimmed().isEmpty()) {
    return "Нужны путь пакета и каталог установки";
  }
  const QFileInfo package(QDir::cleanPath(folder));
  const QDir target(pluginsDir);
  if (!isPackageDirectory(package) ||
      package.absolutePath() != target.absolutePath() ||
      QFileInfo(target.absolutePath()).isSymbolicLink()) {
    return "Можно удалить только папку .yanplugin в каталоге установки";
  }
  QLockFile lock(target.absoluteFilePath(".package-install.lock"));
  if (!lock.tryLock()) return "Каталог пакетов занят другой операцией";
  if (!isPackageDirectory(package) ||
      !QDir(package.absoluteFilePath()).removeRecursively()) {
    return "Не удалось удалить пакет";
  }
  return {};
}
}  // namespace blocknote
