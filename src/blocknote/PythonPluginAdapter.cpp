#include "blocknote/PythonPluginAdapter.hpp"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaObject>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace blocknote {
namespace {
enum RequestState { Idle, Running, Cancelled };

QJsonObject failure(const QString& message) {
  return {{"error", message}};
}

void stopProcess(QProcess& process) {
  if (process.state() != QProcess::NotRunning) {
    process.kill();
    process.waitForFinished(1000);
  }
  if (process.bytesAvailable() > 0) process.readAllStandardOutput();
}

RankResult readScores(const QJsonObject& response, qsizetype count) {
  if (response.contains("error")) return {{}, response["error"].toString()};

  const auto values = response["scores"].toArray();
  if (!response["scores"].isArray() || values.size() != count)
    return {{}, "Плагин вернул неправильное число оценок"};

  QVector<float> scores;
  scores.reserve(count);
  for (const auto& value : values) {
    const double score = value.toDouble();
    if (!value.isDouble() || !std::isfinite(score) || score < -1 || score > 1)
      return {{}, "Плагин вернул некорректную оценку"};
    scores.append(static_cast<float>(score));
  }
  return {scores, {}};
}
}  // namespace

PythonPluginAdapter::PythonPluginAdapter(QString python, QString entry,
                                         QString data)
    : python_(std::move(python)),
      entry_(std::move(entry)),
      data_(std::move(data)),
      process_(new QProcess) {
  process_->moveToThread(&thread_);
  QObject::connect(process_, &QProcess::readyReadStandardError, process_,
                   [process = process_] { process->readAllStandardError(); });
  QObject::connect(&thread_, &QThread::finished, process_,
                   &QObject::deleteLater);
  thread_.start();
}

PythonPluginAdapter::~PythonPluginAdapter() {
  shutdown();
  thread_.quit();
  thread_.wait();
}

bool PythonPluginAdapter::initialize(IPluginContext&) {
  const QFileInfo interpreter(python_);
  const QFileInfo entry(entry_);
  return interpreter.isFile() && interpreter.isExecutable() && entry.isFile() &&
         entry.isReadable() && !data_.isEmpty() && QDir().mkpath(data_);
}

ActionResult PythonPluginAdapter::invoke(QString, const Snapshot&) {
  return {false, "Python-плагин не поддерживает команды редактирования"};
}

void PythonPluginAdapter::cancel() {
  int expected = Running;
  requestState_.compare_exchange_strong(expected, Cancelled);
}

void PythonPluginAdapter::shutdown() {
  stopped_ = true;
  cancel();
  QMetaObject::invokeMethod(
      process_, [this] { stopProcess(*process_); },
      Qt::BlockingQueuedConnection);
}

QJsonObject PythonPluginAdapter::request(QString method, QJsonObject params,
                                         int timeoutMs) {
  QJsonObject reply = failure("Рабочий поток Python недоступен");
  QMetaObject::invokeMethod(
      process_,
      [&] {
        requestState_ = Running;
        if (stopped_) {
          requestState_ = Idle;
          reply = failure("Python-плагин остановлен");
          return;
        }
        reply = exchange(method, params, timeoutMs);
        if (requestState_.exchange(Idle) == Cancelled) {
          stopProcess(*process_);
          reply = failure("Запрос отменён");
        }
      },
      Qt::BlockingQueuedConnection);
  return reply;
}

QJsonObject PythonPluginAdapter::exchange(QString method, QJsonObject params,
                                          int timeoutMs) {
  QDeadlineTimer deadline(std::max(0, timeoutMs));
  auto waitSlice = [&] {
    return static_cast<int>(std::min<qint64>(50, deadline.remainingTime()));
  };
  auto waiting = [&] {
    return requestState_ != Cancelled && !deadline.hasExpired();
  };
  auto reject = [&](const QString& message) {
    stopProcess(*process_);
    return failure(message);
  };

  if (process_->state() == QProcess::NotRunning && waiting()) {
    process_->start(QFileInfo(python_).absoluteFilePath(),
                    {"-u", "-B", QFileInfo(entry_).absoluteFilePath(), "--data",
                     QFileInfo(data_).absoluteFilePath()});
    while (waiting() && process_->state() == QProcess::Starting)
      process_->waitForStarted(waitSlice());
  }
  if (!waiting()) return reject("Истекло время ожидания ответа Python");
  if (process_->state() != QProcess::Running)
    return reject("Не удалось запустить Python: " + process_->errorString());

  if (serial_ == std::numeric_limits<int>::max()) serial_ = 0;
  const int id = ++serial_;
  const QJsonObject message = {
      {"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
  auto line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
  if (process_->write(line) != line.size())
    return reject("Не удалось отправить запрос Python");

  while (!process_->canReadLine() && waiting() &&
         process_->state() == QProcess::Running)
    process_->waitForReadyRead(waitSlice());
  if (!waiting()) return reject("Истекло время ожидания ответа Python");
  if (!process_->canReadLine()) return reject("Python завершился без ответа");

  QJsonParseError parseError;
  const auto document =
      QJsonDocument::fromJson(process_->readLine(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
    return reject("Python вернул некорректный JSON");
  const auto reply = document.object();
  if (reply["jsonrpc"].toString() != QStringLiteral("2.0") ||
      !reply["id"].isDouble() || reply["id"].toDouble() != id)
    return reject("Ответ Python не соответствует запросу");

  if (reply["result"].isObject() && !reply.contains("error"))
    return reply["result"].toObject();
  if (reply["error"].isObject() && !reply.contains("result")) {
    const auto error = reply["error"].toObject();
    const auto message = error["message"].toString();
    if (error["code"].isDouble() && error["message"].isString())
      return failure(message.isEmpty() ? QString("Ошибка Python-плагина")
                                       : message);
  }
  return reject("Python вернул некорректный ответ");
}

RankResult PythonPluginAdapter::rank(QString query,
                                     const QStringList& passages) {
  QJsonObject blocks;
  QJsonArray ids;
  for (qsizetype i = 0; i < passages.size(); ++i) {
    const auto id = QString::number(i);
    blocks.insert(id, passages.at(i));
    ids.append(id);
  }
  return readScores(request("rank",
                            {{"query", query},
                             {"blocks", blocks},
                             {"ids", ids},
                             {"ephemeral", true}},
                            300000),
                    passages.size());
}

RankResult PythonPluginAdapter::indexedRank(QString query,
                                            const QJsonObject& blocks,
                                            const QStringList& ids) {
  return readScores(request("rank",
                            {{"query", query},
                             {"blocks", blocks},
                             {"ids", QJsonArray::fromStringList(ids)}},
                            300000),
                    ids.size());
}
}  // namespace blocknote
