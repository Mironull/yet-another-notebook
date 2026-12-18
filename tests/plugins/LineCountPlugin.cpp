#include "blocknote/PluginApi.hpp"
namespace blocknote {
class LineCountPlugin final : public QObject, public IPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID BLOCKNOTE_IID FILE "lines.json")
  Q_INTERFACES(blocknote::IPlugin)
 public:
  bool initialize(IPluginContext& context) override {
    return context.registerAction("lines", "Посчитать строки", Kind::Code);
  }
  ActionResult invoke(QString action, const Snapshot& block) override {
    if (action != "lines" || block.kind != Kind::Code)
      return {false, "Нужен блок кода"};
    return {true,
            QString("Строк в блоке: %1")
                .arg(block.text.count('\n') +
                     (!block.text.isEmpty() && !block.text.endsWith('\n')))};
  }
  void shutdown() override {}
};
}  // namespace blocknote
#include "LineCountPlugin.moc"
