// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "repositories/GratitudeRepository.h"
#include "repositories/SettingsRepository.h"

#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QTimer>
#include <QWidget>

namespace moodboost {

class GratitudeJournalWidget : public QWidget {
    Q_OBJECT

public:
    explicit GratitudeJournalWidget(GratitudeRepository* repo,
                                    SettingsRepository* settingsRepo,
                                    AIService* aiService,
                                    QWidget* parent = nullptr);

    void reloadHistory();
    void clearForLock();

signals:
    void supportResourcesRequested();

private slots:
    void nextPrompt();
    void saveEntry();
    void requestReflection();
    void saveCurrentReflection();

private:
    void loadPrompts();

    GratitudeRepository* m_repo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    AIService* m_aiService = nullptr;

    QStringList m_prompts;
    int m_promptIndex = 0;
    qint64 m_lastSavedEntryId = 0;
    quint64 m_pendingAiReqId = 0;
    QString m_latestReflectionText;

    QLabel* m_promptLabel = nullptr;
    QLabel* m_timerLabel = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QPushButton* m_reflectBtn = nullptr;
    QFrame* m_reflectionCard = nullptr;
    QLabel* m_reflectionLabel = nullptr;
    QPushButton* m_saveReflectionBtn = nullptr;
    QListWidget* m_historyList = nullptr;

    QElapsedTimer m_sessionElapsed;
    QTimer m_tickTimer;
};

} // namespace moodboost
