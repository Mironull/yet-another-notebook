#pragma once
#include <QMap>
#include <QPluginLoader>
#include <QSettings>
#include <memory>

#include "blocknote/PluginApi.hpp"
namespace blocknote {
struct PluginInfo {
  QString path, id, name, version, state, error;
  int apiVersion = 0;
};
struct Action {
  QString owner, localId, label;
  Kind kind;
  IPlugin* plugin;
};
class PluginContext : public IPluginContext {
  friend class PluginManager;
  QString owner_;
  IPlugin* plugin_ = nullptr;
  bool failed_ = false;
  QMap<QString, Action> actions_;

 public:
  bool registerAction(QString, QString, Kind) override;
  void removeOwner(QString);
  ActionResult invoke(QString key, const Snapshot&);
  QMap<QString, Action> actions() const {
    return actions_;
  }
};
class PluginManager {
  QSettings settings_;
  QVector<PluginInfo> items_;
  QMap<QString, std::shared_ptr<QPluginLoader>> loaders_;
  QMap<QString, IPlugin*> active_;

 public:
  ISearchPlugin* searchProvider() const;
  PluginContext context;
  explicit PluginManager(QString settingsPath)
      : settings_(settingsPath, QSettings::IniFormat) {}
  ~PluginManager();
  void scan(QString directory);
  QVector<PluginInfo> installed() const {
    return items_;
  }
  bool enable(QString id);
  bool disable(QString id);
};
}  // namespace blocknote
