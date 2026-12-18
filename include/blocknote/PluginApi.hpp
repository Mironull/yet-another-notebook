#pragma once
#include <QString>
#include <QtPlugin>
namespace blocknote {
enum class Kind { Group, Text, Code, Image, Task };
struct Snapshot {
  qint64 id;
  Kind kind;
  QString language, text;
};
struct ActionResult {
  bool ok;
  QString message;
};
class IPluginContext {
 public:
  virtual ~IPluginContext() = default;
  virtual bool registerAction(QString localId, QString label, Kind kind) = 0;
};
class IPlugin {
 public:
  virtual ~IPlugin() = default;
  virtual bool initialize(IPluginContext& context) = 0;
  virtual ActionResult invoke(QString localId, const Snapshot& block) = 0;
  virtual void shutdown() = 0;
};
}  // namespace blocknote
#define BLOCKNOTE_IID "org.blocknote.IPlugin/1.0"
Q_DECLARE_INTERFACE(blocknote::IPlugin, BLOCKNOTE_IID)

#include <QStringList>
#include <QVector>
namespace blocknote {
struct RankResult {
  QVector<float> scores;
  QString error;
};
// Дополнительный контракт без изменения интерфейса команд версии 1.
class ISearchPlugin {
 public:
  virtual ~ISearchPlugin() = default;
  virtual RankResult rank(QString query, const QStringList& passages) = 0;
  virtual void cancel() = 0;
};
}  // namespace blocknote
Q_DECLARE_INTERFACE(blocknote::ISearchPlugin, "org.blocknote.ISearchPlugin/1.0")
