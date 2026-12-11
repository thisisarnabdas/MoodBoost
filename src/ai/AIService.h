// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/ModelManager.h"
#include "ai/PromptBuilder.h"
#include "ai/SafetyFilter.h"
#include "core/Types.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <atomic>
#include <cstdint>

namespace moodboost {

class AIWorker;

class AIService : public QObject {
    Q_OBJECT

public:
    enum class TaskKind {
        Chat,
        Affirmation,
        Reflection,
        SearchSuggestions
    };

    explicit AIService(ModelManager* modelManager, QObject* parent = nullptr);
    ~AIService() override;

    void setEnabled(bool enabled);
    bool isEnabled() const noexcept { return m_enabled; }

    void setActiveProfileId(const QString& profileId);
    QString activeProfileId() const { return m_profileId; }

    bool isModelReadyOnDisk() const;
    bool isBusy() const noexcept { return m_activeRequestId != 0; }

    const SafetyFilter& safetyFilter() const { return m_safetyFilter; }

    /// Queues a Companion chat generation (max 400 new tokens, streaming tokens via `tokenReceived`, §4.12).
    quint64 sendChatMessage(const QVector<AIMessage>& history,
                            const QString& userMessage,
                            const QString& latestMoodLabel,
                            bool* userCrisisDetectedOut = nullptr);

    /// Queues a short fresh affirmation request (max 60 tokens, §4.2, §4.12).
    quint64 requestAffirmation(const QString& moodLabel);

    /// Queues a 2–4 sentence supportive reflection on a mood or gratitude note (max 150 tokens, §4.12).
    quint64 requestReflection(const QString& noteText, const QString& entryKind);

    /// Queues a GBNF-grammar-constrained request returning 1–3 short IA wellness search queries (§4.12).
    quint64 requestSearchSuggestions(const QString& moodCategory);

    /// Cancels current generation via atomic flag checked after every token (§4.12).
    void cancelCurrent();

    /// Cancels active generation, clears llama.cpp KV cache memory, and unloads model (called on vault lock §2.6).
    void cancelAndClearMemory();

signals:
    void tokenReceived(quint64 requestId, const QString& visibleTextSoFar);
    void chatFinished(quint64 requestId, const QString& finalReply, bool crisisDetected, bool outputBlocked);
    void affirmationFinished(quint64 requestId, const QString& affirmationText);
    void reflectionFinished(quint64 requestId, const QString& reflectionText, bool crisisDetected);
    void searchSuggestionsFinished(quint64 requestId, const QStringList& queries);
    void requestFailed(quint64 requestId, const QString& errorMessage);

private slots:
    void onWorkerPartialText(quint64 requestId, const QString& rawGenerated);
    void onWorkerCompleted(quint64 requestId, int kindInt, const QString& rawGenerated, bool userCrisis);
    void onWorkerFailed(quint64 requestId, const QString& errorMessage);
    void onInactivityTimeout();

private:
    quint64 nextRequestId();
    bool currentUseNoThink() const;
    void dispatchToWorker(quint64 reqId, TaskKind kind, const QString& prompt, int maxTokens, const QByteArray& gbnf, bool userCrisis);

    ModelManager* m_modelManager = nullptr;
    SafetyFilter m_safetyFilter;
    QThread m_workerThread;
    AIWorker* m_worker = nullptr;
    QTimer m_inactivityTimer;
    std::atomic<bool> m_cancelFlag{false};

    bool m_enabled = false;
    QString m_profileId = QStringLiteral("standard");
    quint64 m_nextId = 1;
    quint64 m_activeRequestId = 0;
};

} // namespace moodboost
