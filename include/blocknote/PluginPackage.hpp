#pragma once
#include "blocknote/PluginManager.hpp"
namespace blocknote {
struct PluginPackage {
  static PluginInfo inspect(QString folder);
  static QString install(QString source, QString pluginsDir);
  static QString remove(QString folder, QString pluginsDir);
};
}  // namespace blocknote
