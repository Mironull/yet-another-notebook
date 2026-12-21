#include <QLocale>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

#include "blocknote/MainWindow.hpp"
namespace blocknote {
QString similarityPercent(float value) {
  const double percent = std::clamp(value, -1.0f, 1.0f) * 100.0;
  const double display = std::abs(percent) < 0.05 ? 0.0 : percent;
  const QLocale locale(QLocale::Russian, QLocale::Russia);
  return locale.toString(display, 'f', 1) + QStringLiteral("\u00a0%");
}

void MainWindow::updateProvider() {
  bool enabled = plugins.searchProvider() != nullptr;
  semantic->setVisible(enabled);
  if (!enabled) semantic->setChecked(false);
}
void MainWindow::cancelRanking(bool wait) {
  ++revision;
  debounce.stop();
  if (ranking.isRunning()) {
    if (auto* provider = plugins.searchProvider()) provider->cancel();
    if (wait) ranking.waitForFinished();
  }
  searchMessage.clear();
}
void MainWindow::startRanking() {
  if (ranking.isRunning()) {
    debounce.start();
    return;
  }
  auto* provider = plugins.searchProvider();
  if (!provider || !semantic->isChecked() || pages->currentWidget() != library)
    return;
  const auto text = semantic->property("request").toString();
  QStringList input, ids;
  QJsonObject blocks;
  QMap<Id, Hit> candidates;
  for (const auto& hit : hits) candidates.insert(hit.id, hit);
  passages.clear();
  auto notes = repo.list();
  if (!repo.error.isEmpty()) {
    searchMessage = repo.error;
    hits.clear();
    drawCards();
    return;
  }
  auto* adapter = dynamic_cast<PythonPluginAdapter*>(provider);
  for (const auto& note : notes) {
    auto root = note->root.id;
    bool candidate = candidates.contains(root);
    if (!candidate && !adapter) continue;
    auto hit = candidates.value(root);
    bool empty = true;
    auto add = [&](Id id, QString body) {
      empty = false;
      auto key = QString::number(root) + ":" + QString::number(id);
      auto value = note->root.title.simplified() + '\n' + body;
      if (adapter) blocks.insert(key, value);
      if (!candidate) return;
      ids << key;
      Hit passage = hit;
      passage.block = id;
      passage.snippet = body.simplified().left(150);
      passages.append(passage);
      input << value;
    };

    std::function<void(const CompositeBlock&)> visit =
        [&](const CompositeBlock& group) {
          for (const auto& item : group.children) {
            if (auto* nested =
                    dynamic_cast<const CompositeBlock*>(item.get())) {
              if (!nested->title.isEmpty()) add(item->id, nested->title);
              visit(*nested);
            } else {
              QString body = (item->title + " " + item->plainText()).trimmed();
              if (!body.isEmpty()) add(item->id, body);
            }
          }
        };
    visit(note->root);
    if (empty) add(0, {});
  }
  runningRevision = revision;
  ranking.setFuture(QtConcurrent::run([provider, text, input, adapter, blocks,
                                       ids]() -> RankResult {
    try {
      if (adapter) return adapter->indexedRank(text, blocks, ids);
      return provider->rank(text, input);
    } catch (...) {
      return {{}, "Ошибка плагина поиска. Переключитесь на поиск по словам."};
    }
  }));
}
void MainWindow::finishRanking() {
  if (revision != runningRevision) return;
  auto result = ranking.result();
  hits.clear();
  searchMessage = result.error;
  if (searchMessage.isEmpty() &&
      (result.scores.size() != passages.size() ||
       !std::all_of(result.scores.begin(), result.scores.end(),
                    [](float s) { return std::isfinite(s); })))
    searchMessage = "Плагин вернул некорректные оценки";
  if (searchMessage.isEmpty()) {
    QList<int> order;
    for (int i = 0; i < passages.size(); ++i) order << i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
      return result.scores[a] > result.scores[b];
    });
    QSet<Id> seen;
    for (int i : order) {
      auto hit = passages[i];
      if (seen.contains(hit.id)) continue;
      hit.similarity = result.scores[i];
      hits.append(hit);
      seen.insert(hit.id);
      if (hits.size() == 10) break;
    }
  }
  passages.clear();
  drawCards();
}
}  // namespace blocknote
