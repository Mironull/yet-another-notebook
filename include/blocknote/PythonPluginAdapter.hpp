#pragma once
#include <QJsonObject>
#include <QProcess>
#include <QThread>
#include <atomic>

#include "blocknote/PluginApi.hpp"
namespace blocknote {
class PythonPluginAdapter final : public IPlugin, public ISearchPlugin {
  QString python_, entry_, data_;
  QThread thread_;
  QProcess* process_ = nullptr;
  std::atomic_int requestState_{0};
  int serial_ = 0;
  std::atomic_bool stopped_{false};
  QJsonObject exchange(QString method, QJsonObject params, int timeoutMs);

 public:
  PythonPluginAdapter(QString python, QString entry, QString data);
  ~PythonPluginAdapter() override;
  bool initialize(IPluginContext&) override;
  ActionResult invoke(QString, const Snapshot&) override;
  void shutdown() override;
  void cancel() override;
  QJsonObject request(QString method, QJsonObject params = {},
                      int timeoutMs = 30000);
  RankResult rank(QString query, const QStringList& passages) override;
  RankResult indexedRank(QString query, const QJsonObject& blocks,
                         const QStringList& ids);
};
}  // namespace blocknote
