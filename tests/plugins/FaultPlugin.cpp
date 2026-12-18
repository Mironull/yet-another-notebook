#include "blocknote/PluginApi.hpp"
namespace blocknote {
#ifdef wrong_interface
class FaultPlugin : public QObject {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID BLOCKNOTE_IID FILE "lines.json")
};
#else
class FaultPlugin : public QObject, public IPlugin {
  Q_OBJECT
#ifdef wrong_api
  Q_PLUGIN_METADATA(IID BLOCKNOTE_IID FILE "wrong.json")
#else
  Q_PLUGIN_METADATA(IID BLOCKNOTE_IID FILE "lines.json")
#endif
  Q_INTERFACES(blocknote::IPlugin)
 public:
  bool initialize(IPluginContext& c) override {
    c.registerAction("x", "Пример", Kind::Code);
#ifdef duplicate_key
    c.registerAction("x", "Повтор", Kind::Code);
    return true;
#else
    return false;
#endif
  }
  void shutdown() override {}
  ActionResult invoke(QString, const Snapshot&) override {
    return {false, {}};
  }
};
#endif
}  // namespace blocknote
#include "FaultPlugin.moc"
