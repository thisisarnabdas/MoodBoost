// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai/AIService.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QThread>
#include <algorithm>
#include <ggml-backend.h>
#include <llama.h>
#include <mutex>
#include <string>
#include <vector>

namespace moodboost {

namespace {

std::once_flag g_llamaBackendInitFlag;

void ensureLlamaBackendInitialized() {
    std::call_once(g_llamaBackendInitFlag, []() {
        // Load dynamic ggml CPU/GPU backends from the executable directory first (needed for standalone bundles)
        const QByteArray appDir = QCoreApplication::applicationDirPath().toUtf8();
        if (!appDir.isEmpty()) {
            ggml_backend_load_all_from_path(appDir.constData());
        }
        ggml_backend_load_all();
        llama_backend_init();
    });
}

template <typename Fn>
llama_sampler* initPenaltiesCompat(Fn fn, const llama_vocab* vocab, int32_t lastN, float repeat, float freq, float present) {
    if constexpr (requires { fn(lastN, repeat, freq, present); }) {
        return fn(lastN, repeat, freq, present);
    } else {
        const int32_t nVocab = vocab ? llama_vocab_n_tokens(vocab) : 0;
        return fn(nVocab, lastN, repeat, freq, present);
    }
}

} // namespace

class AIWorker : public QObject {
    Q_OBJECT

public:
    explicit AIWorker(std::atomic<bool>* cancelFlag, QObject* parent = nullptr)
        : QObject(parent)
        , m_cancelFlag(cancelFlag) {}

    ~AIWorker() override {
        unloadModel();
    }

public slots:
    void runInference(quint64 requestId,
                      int kindInt,
                      const QString& modelPath,
                      const QString& promptText,
                      int maxNewTokens,
                      const QByteArray& gbnfGrammar,
                      bool userCrisis) {
        if (m_cancelFlag && m_cancelFlag->load()) {
            return;
        }

        ensureLlamaBackendInitialized();

        if (!ensureModelLoaded(modelPath)) {
            emit failed(requestId, QStringLiteral("Unable to load local GGUF model file."));
            return;
        }

        // Clear KV cache memory before every independent generation
        llama_memory_clear(llama_get_memory(m_ctx), true);

        const llama_vocab* vocab = llama_model_get_vocab(m_model);
        if (!vocab) {
            emit failed(requestId, QStringLiteral("Model vocabulary is unavailable."));
            return;
        }

        const QByteArray promptUtf8 = promptText.toUtf8();
        const int32_t needed = -llama_tokenize(vocab,
                                               promptUtf8.constData(),
                                               static_cast<int32_t>(promptUtf8.size()),
                                               nullptr,
                                               0,
                                               true,
                                               true);
        if (needed <= 0) {
            emit failed(requestId, QStringLiteral("Failed to tokenize prompt."));
            return;
        }

        std::vector<llama_token> tokens(static_cast<std::size_t>(needed));
        const int32_t nPrompt = llama_tokenize(vocab,
                                               promptUtf8.constData(),
                                               static_cast<int32_t>(promptUtf8.size()),
                                               tokens.data(),
                                               static_cast<int32_t>(tokens.size()),
                                               true,
                                               true);
        if (nPrompt <= 0) {
            emit failed(requestId, QStringLiteral("Prompt tokenization returned zero tokens."));
            return;
        }
        tokens.resize(static_cast<std::size_t>(nPrompt));

        // Guard against exceeding the 4096 context window (§4.12)
        const int32_t ctxLimit = 4096;
        const int32_t maxPromptAllowed = std::max<int32_t>(256, ctxLimit - maxNewTokens - 8);
        if (static_cast<int32_t>(tokens.size()) > maxPromptAllowed) {
            tokens.erase(tokens.begin(), tokens.end() - maxPromptAllowed);
        }

        // Decode prompt in 512-token batches
        constexpr int32_t kBatchSize = 512;
        for (int32_t pos = 0; pos < static_cast<int32_t>(tokens.size()); pos += kBatchSize) {
            if (m_cancelFlag && m_cancelFlag->load()) {
                llama_memory_clear(llama_get_memory(m_ctx), true);
                return;
            }
            const int32_t chunk = std::min<int32_t>(kBatchSize, static_cast<int32_t>(tokens.size()) - pos);
            llama_batch batch = llama_batch_get_one(tokens.data() + pos, chunk);
            if (llama_decode(m_ctx, batch) != 0) {
                emit failed(requestId, QStringLiteral("llama_decode failed while evaluating prompt."));
                return;
            }
        }

        // Build sampler chain (§4.12): optional GBNF grammar -> repeat penalty 1.1 -> top-p 0.9 -> temp 0.7 -> dist
        llama_sampler* chain = llama_sampler_chain_init(llama_sampler_chain_default_params());
        if (!gbnfGrammar.isEmpty()) {
            llama_sampler* grammarSmpl = llama_sampler_init_grammar(vocab, gbnfGrammar.constData(), "root");
            if (grammarSmpl != nullptr) {
                llama_sampler_chain_add(chain, grammarSmpl);
            }
        }
        llama_sampler_chain_add(chain, initPenaltiesCompat(llama_sampler_init_penalties, vocab, 64, 1.10f, 0.0f, 0.0f));
        llama_sampler_chain_add(chain, llama_sampler_init_top_p(0.90f, 1));
        llama_sampler_chain_add(chain, llama_sampler_init_temp(0.70f));
        llama_sampler_chain_add(chain, llama_sampler_init_dist(QRandomGenerator::global()->generate()));

        QByteArray generatedUtf8;
        for (int step = 0; step < maxNewTokens; ++step) {
            if (m_cancelFlag && m_cancelFlag->load()) {
                llama_sampler_free(chain);
                llama_memory_clear(llama_get_memory(m_ctx), true);
                return;
            }

            llama_token newToken = llama_sampler_sample(chain, m_ctx, -1);
            if (llama_vocab_is_eog(vocab, newToken)) {
                break;
            }

            char pieceBuf[256]{};
            const int32_t pieceLen = llama_token_to_piece(vocab, newToken, pieceBuf, sizeof(pieceBuf), 0, false);
            if (pieceLen > 0) {
                const int32_t safeLen = std::min<int32_t>(pieceLen, static_cast<int32_t>(sizeof(pieceBuf)));
                generatedUtf8.append(pieceBuf, safeLen);
                if (generatedUtf8.endsWith("<|im_end|>")) {
                    generatedUtf8.chop(10);
                    break;
                }
                emit partialText(requestId, QString::fromUtf8(generatedUtf8));
            }

            llama_batch nextBatch = llama_batch_get_one(&newToken, 1);
            if (llama_decode(m_ctx, nextBatch) != 0) {
                break;
            }
        }

        llama_sampler_free(chain);
        emit completed(requestId, kindInt, QString::fromUtf8(generatedUtf8), userCrisis);
    }

    void clearMemoryAndUnload() {
        if (m_ctx != nullptr) {
            llama_memory_clear(llama_get_memory(m_ctx), true);
        }
        unloadModel();
    }

signals:
    void partialText(quint64 requestId, const QString& rawGenerated);
    void completed(quint64 requestId, int kindInt, const QString& rawGenerated, bool userCrisis);
    void failed(quint64 requestId, const QString& errorMessage);

private:
    bool ensureModelLoaded(const QString& modelPath) {
        if (m_model != nullptr && m_ctx != nullptr && m_loadedPath == modelPath) {
            return true;
        }
        unloadModel();

        if (!QFileInfo::exists(modelPath)) {
            return false;
        }

        llama_model_params mparams = llama_model_default_params();
        m_model = llama_model_load_from_file(modelPath.toUtf8().constData(), mparams);
        if (m_model == nullptr) {
            return false;
        }

        llama_context_params cparams = llama_context_default_params();
        cparams.n_ctx = 4096;
        cparams.n_batch = 512;
        const int hwThreads = std::clamp(QThread::idealThreadCount() - 1, 1, 8);
        cparams.n_threads = hwThreads;
        cparams.n_threads_batch = hwThreads;

        m_ctx = llama_init_from_model(m_model, cparams);
        if (m_ctx == nullptr) {
            llama_model_free(m_model);
            m_model = nullptr;
            return false;
        }

        m_loadedPath = modelPath;
        return true;
    }

    void unloadModel() {
        if (m_ctx != nullptr) {
            llama_free(m_ctx);
            m_ctx = nullptr;
        }
        if (m_model != nullptr) {
            llama_model_free(m_model);
            m_model = nullptr;
        }
        m_loadedPath.clear();
    }

    std::atomic<bool>* m_cancelFlag = nullptr;
    llama_model* m_model = nullptr;
    llama_context* m_ctx = nullptr;
    QString m_loadedPath;
};

AIService::AIService(ModelManager* modelManager, QObject* parent)
    : QObject(parent)
    , m_modelManager(modelManager) {
    m_worker = new AIWorker(&m_cancelFlag);
    m_worker->moveToThread(&m_workerThread);

    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &AIWorker::partialText, this, &AIService::onWorkerPartialText);
    connect(m_worker, &AIWorker::completed, this, &AIService::onWorkerCompleted);
    connect(m_worker, &AIWorker::failed, this, &AIService::onWorkerFailed);

    m_workerThread.start();

    // Unload model after 10 minutes of AI inactivity (§4.12)
    m_inactivityTimer.setSingleShot(true);
    m_inactivityTimer.setInterval(10 * 60 * 1000);
    connect(&m_inactivityTimer, &QTimer::timeout, this, &AIService::onInactivityTimeout);
}

AIService::~AIService() {
    m_inactivityTimer.stop();
    m_cancelFlag.store(true);
    m_activeRequestId = 0;
    if (m_workerThread.isRunning()) {
        if (m_worker != nullptr) {
            QMetaObject::invokeMethod(m_worker, &AIWorker::clearMemoryAndUnload, Qt::QueuedConnection);
        }
        m_workerThread.quit();
        m_workerThread.wait(1500);
    }
}

void AIService::setEnabled(bool enabled) {
    m_enabled = enabled;
    if (!enabled) {
        cancelAndClearMemory();
    }
}

void AIService::setActiveProfileId(const QString& profileId) {
    if (m_profileId != profileId && !profileId.trimmed().isEmpty()) {
        m_profileId = profileId.trimmed();
        cancelAndClearMemory();
    }
}

bool AIService::isModelReadyOnDisk() const {
    if (!m_modelManager) {
        return false;
    }
    if (m_modelManager->isModelInstalled(m_profileId)) {
        return true;
    }
    // Fallback check: if another manifest profile (e.g. Lite) is installed on disk, allow using it seamlessly
    for (const auto& p : m_modelManager->availableProfiles()) {
        if (m_modelManager->isModelInstalled(p.id)) {
            return true;
        }
    }
    return false;
}

bool AIService::currentUseNoThink() const {
    if (!m_modelManager) {
        return true;
    }
    QString effectiveId = m_profileId;
    if (!m_modelManager->isModelInstalled(effectiveId)) {
        for (const auto& p : m_modelManager->availableProfiles()) {
            if (m_modelManager->isModelInstalled(p.id)) {
                effectiveId = p.id;
                break;
            }
        }
    }
    const auto p = m_modelManager->profileById(effectiveId);
    return p.has_value() ? p->useNoThink : true;
}

quint64 AIService::nextRequestId() {
    return m_nextId++;
}

void AIService::dispatchToWorker(quint64 reqId,
                                 TaskKind kind,
                                 const QString& prompt,
                                 int maxTokens,
                                 const QByteArray& gbnf,
                                 bool userCrisis) {
    QString effectiveProfileId = m_profileId;
    if (m_modelManager && !m_modelManager->isModelInstalled(effectiveProfileId)) {
        for (const auto& p : m_modelManager->availableProfiles()) {
            if (m_modelManager->isModelInstalled(p.id)) {
                effectiveProfileId = p.id;
                m_profileId = p.id;
                break;
            }
        }
    }

    if (!m_enabled || !m_modelManager || !m_modelManager->isModelInstalled(effectiveProfileId)) {
        // Emit asynchronously so caller can store returned `reqId` before receiving `requestFailed`
        QMetaObject::invokeMethod(this, [this, reqId]() {
            emit requestFailed(reqId, QStringLiteral("Local AI model is not enabled or not downloaded yet."));
        }, Qt::QueuedConnection);
        return;
    }

    m_inactivityTimer.stop();
    m_cancelFlag.store(false);
    m_activeRequestId = reqId;
    const QString modelPath = m_modelManager->modelFilePath(effectiveProfileId);
    const int kindInt = static_cast<int>(kind);

    QMetaObject::invokeMethod(m_worker, [worker = m_worker, reqId, kindInt, modelPath, prompt, maxTokens, gbnf, userCrisis]() {
        worker->runInference(reqId, kindInt, modelPath, prompt, maxTokens, gbnf, userCrisis);
    }, Qt::QueuedConnection);
}

quint64 AIService::sendChatMessage(const QVector<AIMessage>& history,
                                   const QString& userMessage,
                                   const QString& latestMoodLabel,
                                   bool* userCrisisDetectedOut) {
    const quint64 reqId = nextRequestId();
    const bool userCrisis = m_safetyFilter.detectCrisis(userMessage);
    if (userCrisisDetectedOut != nullptr) {
        *userCrisisDetectedOut = userCrisis;
    }

    const QString sysPrompt = PromptBuilder::buildCompanionSystemPrompt(
        currentUseNoThink(), latestMoodLabel, userCrisis);
    const QString fullPrompt = PromptBuilder::buildTrimmedCompanionPrompt(
        sysPrompt, history, userMessage, 4096, 400);

    dispatchToWorker(reqId, TaskKind::Chat, fullPrompt, 400, QByteArray(), userCrisis);
    return reqId;
}

quint64 AIService::requestAffirmation(const QString& moodLabel) {
    const quint64 reqId = nextRequestId();
    const QString prompt = PromptBuilder::buildAffirmationPrompt(currentUseNoThink(), moodLabel);
    dispatchToWorker(reqId, TaskKind::Affirmation, prompt, 60, QByteArray(), false);
    return reqId;
}

quint64 AIService::requestReflection(const QString& noteText, const QString& entryKind) {
    const quint64 reqId = nextRequestId();
    const bool userCrisis = m_safetyFilter.detectCrisis(noteText);
    const QString prompt = PromptBuilder::buildReflectionPrompt(currentUseNoThink(), noteText, entryKind);
    dispatchToWorker(reqId, TaskKind::Reflection, prompt, 150, QByteArray(), userCrisis);
    return reqId;
}

quint64 AIService::requestSearchSuggestions(const QString& moodCategory) {
    const quint64 reqId = nextRequestId();
    const QString prompt = PromptBuilder::buildSearchSuggestionsPrompt(currentUseNoThink(), moodCategory);
    const QByteArray grammar = PromptBuilder::searchSuggestionsGbnfGrammar();
    dispatchToWorker(reqId, TaskKind::SearchSuggestions, prompt, 80, grammar, false);
    return reqId;
}

void AIService::cancelCurrent() {
    m_cancelFlag.store(true);
    m_activeRequestId = 0;
}

void AIService::cancelAndClearMemory() {
    m_inactivityTimer.stop();
    m_cancelFlag.store(true);
    m_activeRequestId = 0;
    if (m_worker != nullptr) {
        QMetaObject::invokeMethod(m_worker, &AIWorker::clearMemoryAndUnload, Qt::QueuedConnection);
    }
}

void AIService::onWorkerPartialText(quint64 requestId, const QString& rawGenerated) {
    if (requestId != m_activeRequestId) {
        return;
    }
    const QString visible = PromptBuilder::stripThinkBlocks(rawGenerated);
    if (!visible.isEmpty()) {
        emit tokenReceived(requestId, visible);
    }
}

void AIService::onWorkerCompleted(quint64 requestId, int kindInt, const QString& rawGenerated, bool userCrisis) {
    if (m_activeRequestId == requestId) {
        m_activeRequestId = 0;
    }
    m_inactivityTimer.start();

    const TaskKind kind = static_cast<TaskKind>(kindInt);
    const FilteredOutputResult filtered = m_safetyFilter.filterModelOutput(rawGenerated);
    const bool anyCrisis = userCrisis || filtered.crisisDetected;

    switch (kind) {
    case TaskKind::Chat:
        emit chatFinished(requestId, filtered.text, anyCrisis, filtered.wasBlocked);
        break;
    case TaskKind::Affirmation:
        if (filtered.wasBlocked || anyCrisis || filtered.text.isEmpty()) {
            emit requestFailed(requestId, QStringLiteral("AI affirmation filtered by SafetyFilter."));
        } else {
            emit affirmationFinished(requestId, filtered.text);
        }
        break;
    case TaskKind::Reflection:
        emit reflectionFinished(requestId, filtered.text, anyCrisis);
        break;
    case TaskKind::SearchSuggestions: {
        QStringList queries;
        if (!filtered.wasBlocked && !anyCrisis && PromptBuilder::parseSearchSuggestionsJson(rawGenerated, queries)) {
            emit searchSuggestionsFinished(requestId, queries);
        } else {
            emit requestFailed(requestId, QStringLiteral("Search suggestions output failed grammar or safety validation."));
        }
        break;
    }
    }
}

void AIService::onWorkerFailed(quint64 requestId, const QString& errorMessage) {
    if (m_activeRequestId == requestId) {
        m_activeRequestId = 0;
    }
    m_inactivityTimer.start();
    emit requestFailed(requestId, errorMessage);
}

void AIService::onInactivityTimeout() {
    if (m_activeRequestId == 0 && m_worker != nullptr) {
        QMetaObject::invokeMethod(m_worker, &AIWorker::clearMemoryAndUnload, Qt::QueuedConnection);
    }
}

} // namespace moodboost

#include "AIService.moc"
