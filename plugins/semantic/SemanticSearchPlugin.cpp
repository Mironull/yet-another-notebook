#include <ggml-backend.h>
#include <llama.h>

#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QVariant>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <numeric>
#include <vector>

#include "blocknote/PluginApi.hpp"

namespace blocknote {

namespace {

const int kTokenLimit = 512;
const int kTitleTokenLimit = kTokenLimit / 2;
const int kCacheBytes = 16 * 1024 * 1024;
const llama_token kBeginToken = 0;
const llama_token kEndToken = 2;
const llama_token kUnknownToken = 3;

using Tokens = std::vector<llama_token>;
using Embedding = QVector<float>;
using Embeddings = QVector<Embedding>;

struct Piece {
  llama_token id;
  float score;
};

struct Segmentation {
  float score = -std::numeric_limits<float>::infinity();
  qsizetype previous = 0;
  llama_token token = kUnknownToken;
};

}  // namespace

class SemanticSearchPlugin final : public QObject,
                                   public IPlugin,
                                   public ISearchPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID BLOCKNOTE_IID FILE "semantic.json")
  Q_INTERFACES(blocknote::IPlugin blocknote::ISearchPlugin)

 public:
  ~SemanticSearchPlugin() override {
    shutdown();
  }

  bool initialize(IPluginContext&) override {
    const QVariant overridePath =
        QCoreApplication::instance()->property("semanticModel");
    modelPath_ = QCoreApplication::applicationDirPath() +
                 "/../Resources/semantic/model.gguf";
    if (overridePath.isValid()) {
      modelPath_ = overridePath.toString();
    }
    QFile modelFile(modelPath_);
    const QFileInfo tokenizerFile(tokenizerPath());
    return QFileInfo(modelFile).isFile() &&
           modelFile.open(QIODevice::ReadOnly) && tokenizerFile.isFile() &&
           tokenizerFile.isReadable();
  }

  ActionResult invoke(QString, const Snapshot&) override {
    return {false, "Поиск по смыслу не добавляет действий для блоков"};
  }

  // Менеджер завершает фоновую работу перед освобождением модели.
  void shutdown() override {
    cache_.clear();
    pieces_.clear();
    context_.reset();
    model_.reset();
    if (backendInitialized_) {
      llama_backend_free();
      backendInitialized_ = false;
    }
  }

  void cancel() override {
    cancelled_ = true;
  }

  RankResult rank(QString query, const QStringList& passages) override {
    cancelled_ = false;
    QVector<float> scores(passages.size(), 0.0f);
    if (query.trimmed().isEmpty() || passages.isEmpty()) {
      return {scores, {}};
    }
    if (!loadModel()) {
      return {{}, "Не удалось загрузить модель или словарь поиска по смыслу"};
    }

    Embeddings queryEmbedding;
    if (!embedText("query: ", {}, query, false, queryEmbedding)) {
      return embeddingError();
    }

    for (qsizetype i = 0; i < passages.size(); ++i) {
      if (cancelled_) {
        return embeddingError();
      }
      const QString& passage = passages[i];
      const Embeddings* vectors = cache_.object(passage);
      Embeddings computed;
      if (!vectors) {
        const qsizetype newline = passage.indexOf('\n');
        QString title;
        QString body = passage;
        if (newline >= 0) {
          title = passage.first(newline);
          body = passage.sliced(newline + 1);
        }
        if (!embedText("passage: ", title, body, true, computed)) {
          return embeddingError();
        }
        const qsizetype cost =
            computed.size() * queryEmbedding.front().size() * sizeof(float) +
            passage.size() * sizeof(QChar) + 128;
        if (cost <= kCacheBytes) {
          cache_.insert(passage, new Embeddings(computed), cost);
        }
        vectors = &computed;
      }

      float bestScore = -1.0f;
      for (const Embedding& vector : *vectors) {
        const Embedding& queryVector = queryEmbedding.front();
        const float score = std::inner_product(
            queryVector.begin(), queryVector.end(), vector.begin(), 0.0f);
        bestScore = std::max(bestScore, score);
      }
      scores[i] = bestScore;
    }
    return {scores, {}};
  }

 private:
  QString tokenizerPath() const {
    return QFileInfo(modelPath_).absolutePath() + "/tokenizer.json";
  }

  // Номера токенов из словаря должны совпадать со строками матрицы весов.
  bool loadTokenizer() {
    QFile file(tokenizerPath());
    if (!file.open(QIODevice::ReadOnly)) {
      return false;
    }
    const QJsonObject model = QJsonDocument::fromJson(file.readAll())
                                  .object()
                                  .value("model")
                                  .toObject();
    const QJsonArray vocab = model.value("vocab").toArray();
    const llama_vocab* modelVocab = llama_model_get_vocab(model_.get());
    if (model.value("type").toString() != "Unigram" ||
        model.value("unk_id").toInt(-1) != kUnknownToken ||
        vocab.size() <= kUnknownToken ||
        vocab.size() > llama_vocab_n_tokens(modelVocab)) {
      return false;
    }

    QHash<QString, Piece> pieces;
    pieces.reserve(vocab.size());
    longestPiece_ = 0;
    unknownScore_ = 0.0f;
    for (int id = 0; id < vocab.size(); ++id) {
      const QJsonArray entry = vocab.at(id).toArray();
      const QString piece = entry.at(0).toString();
      const float score = entry.at(1).toDouble();
      const QString savedPiece =
          QString::fromUtf8(llama_vocab_get_text(modelVocab, id));
      // При записи GGUF BERT помечает начало слова и снимает префикс ##.
      const QString bertPiece =
          piece.startsWith("##") ? piece.sliced(2) : u'▁' + piece;
      if (piece.isEmpty() || !entry.at(1).isDouble() ||
          (piece != savedPiece && bertPiece != savedPiece)) {
        return false;
      }
      pieces.insert(piece, {id, score});
      longestPiece_ = std::max(longestPiece_, piece.size());
      unknownScore_ = std::min(unknownScore_, score);
    }
    unknownScore_ -= 10.0f;
    pieces_ = std::move(pieces);
    return true;
  }

  // Для каждой границы запоминаем разбиение префикса с наибольшей
  // суммой оценок. Восстанавливаем цепочку от конца текста к началу.
  Tokens tokenize(const QString& input) const {
    QString text = input.normalized(QString::NormalizationForm_KC).simplified();
    if (text.isEmpty()) {
      return {};
    }
    text.replace(u' ', u'▁');
    text.prepend(u'▁');

    QVector<Segmentation> paths(text.size() + 1);
    paths[0].score = 0.0f;
    for (qsizetype start = 0; start < text.size(); ++start) {
      if (!std::isfinite(paths[start].score)) {
        continue;
      }
      if (cancelled_) {
        return {};
      }
      const qsizetype symbolLength = text[start].isHighSurrogate() &&
                                             start + 1 < text.size() &&
                                             text[start + 1].isLowSurrogate()
                                         ? 2
                                         : 1;
      const qsizetype limit = std::min(longestPiece_, text.size() - start);
      bool knownSymbol = false;
      for (qsizetype length = symbolLength; length <= limit; ++length) {
        const auto piece = pieces_.constFind(text.mid(start, length));
        if (piece == pieces_.cend()) {
          continue;
        }
        knownSymbol |= length == symbolLength;
        Segmentation& next = paths[start + length];
        const float score = paths[start].score + piece->score;
        if (score > next.score) {
          next = {score, start, piece->id};
        }
      }
      Segmentation& unknown = paths[start + symbolLength];
      const float score = paths[start].score + unknownScore_;
      if (!knownSymbol && score > unknown.score) {
        unknown = {score, start, kUnknownToken};
      }
    }

    Tokens result;
    for (qsizetype end = text.size(); end > 0; end = paths[end].previous) {
      const llama_token token = paths[end].token;
      if (token != kUnknownToken || result.empty() || result.back() != token) {
        result.push_back(token);
      }
    }
    std::reverse(result.begin(), result.end());
    return result;
  }

  bool loadModel() {
    if (context_) {
      return true;
    }

    QFile weights(modelPath_);
    QCryptographicHash checksum(QCryptographicHash::Sha256);
    if (!weights.open(QIODevice::ReadOnly) || !checksum.addData(&weights) ||
        checksum.result().toHex() != E5_SHA)
      return false;
    if (!backendInitialized_) {
      const QByteArray backendPath =
          QFile::encodeName(QFileInfo(modelPath_).absolutePath());
      ggml_backend_load_all_from_path(backendPath.constData());
      llama_backend_init();
      backendInitialized_ = true;
    }

    auto modelParams = llama_model_default_params();
    ggml_backend_dev_t accelerators[] = {nullptr};
    modelParams.devices = accelerators;
    modelParams.n_gpu_layers = 0;
    const QByteArray modelPath = QFile::encodeName(modelPath_);
    model_.reset(
        llama_model_load_from_file(modelPath.constData(), modelParams));
    if (!model_ || !loadTokenizer()) {
      model_.reset();
      return false;
    }

    auto params = llama_context_default_params();
    params.n_ctx = kTokenLimit;
    params.n_batch = kTokenLimit;
    params.n_ubatch = kTokenLimit;
    params.n_threads = std::clamp(QThread::idealThreadCount(), 1, 4);
    params.n_threads_batch = params.n_threads;
    params.embeddings = true;
    params.pooling_type = LLAMA_POOLING_TYPE_MEAN;
    params.offload_kqv = false;
    params.op_offload = false;
    context_.reset(llama_init_from_model(model_.get(), params));
    if (!context_) {
      model_.reset();
      return false;
    }
    return true;
  }

  // Заголовок и префикс повторяются в каждом фрагменте. Длинный запрос
  // обрезается, а длинный блок сравнивается с запросом по всем фрагментам.
  bool embedText(const QString& prefix, const QString& title,
                 const QString& body, bool split, Embeddings& result) {
    Tokens first = tokenize(prefix);
    Tokens titleTokens = tokenize(title);
    const Tokens bodyTokens = tokenize(body);
    if (titleTokens.size() > kTitleTokenLimit) {
      titleTokens.resize(kTitleTokenLimit);
    }
    first.insert(first.begin(), kBeginToken);
    first.insert(first.end(), titleTokens.begin(), titleTokens.end());
    const size_t room = kTokenLimit - first.size() - 1;
    size_t offset = 0;
    do {
      if (cancelled_) {
        return false;
      }
      const size_t count = std::min(room, bodyTokens.size() - offset);
      Tokens fragment = first;
      fragment.insert(fragment.end(), bodyTokens.begin() + offset,
                      bodyTokens.begin() + offset + count);
      fragment.push_back(kEndToken);
      Embedding vector = embed(fragment);
      if (vector.isEmpty()) {
        return false;
      }
      result.append(std::move(vector));
      offset += count;
    } while (split && offset < bodyTokens.size());
    return true;
  }

  // Косинусная близость нормированных векторов равна их скалярному
  // произведению.
  Embedding embed(Tokens& fragment) {
    if (fragment.empty()) {
      return {};
    }
    llama_batch batch = llama_batch_get_one(
        fragment.data(), static_cast<int32_t>(fragment.size()));
    std::vector<int8_t> output(fragment.size(), 1);
    batch.logits = output.data();
    const llama_memory_t memory = llama_get_memory(context_.get());
    if (memory) {
      llama_memory_clear(memory, true);
    }
    const int32_t status = !memory || llama_model_has_encoder(model_.get())
                               ? llama_encode(context_.get(), batch)
                               : llama_decode(context_.get(), batch);
    if (status != 0) {
      return {};
    }
    const float* vector = llama_get_embeddings_seq(context_.get(), 0);
    const int32_t size = llama_model_n_embd_out(model_.get());
    if (!vector || size <= 0) {
      return {};
    }
    const float norm =
        std::sqrt(std::inner_product(vector, vector + size, vector, 0.0f));
    if (!std::isfinite(norm) || norm <= 0.0f) {
      return {};
    }
    Embedding result(size);
    std::transform(vector, vector + size, result.begin(),
                   [norm](float value) { return value / norm; });
    return result;
  }

  RankResult embeddingError() const {
    if (cancelled_) {
      return {{}, "Поиск по смыслу отменён"};
    }
    return {{}, "Не удалось вычислить близость фрагментов"};
  }

  QString modelPath_;
  bool backendInitialized_ = false;
  std::atomic_bool cancelled_{false};
  std::unique_ptr<llama_model, decltype(&llama_model_free)> model_{
      nullptr, llama_model_free};
  std::unique_ptr<llama_context, decltype(&llama_free)> context_{nullptr,
                                                                 llama_free};
  QHash<QString, Piece> pieces_;
  qsizetype longestPiece_ = 0;
  float unknownScore_ = 0.0f;
  QCache<QString, Embeddings> cache_{kCacheBytes};
};

}  // namespace blocknote

#include "SemanticSearchPlugin.moc"
