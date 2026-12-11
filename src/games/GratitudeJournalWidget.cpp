// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/GratitudeJournalWidget.h"

#include "services/ThemeService.h"

#include <QDateTime>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidgetItem>
#include <QRandomGenerator>
#include <QVBoxLayout>

namespace moodboost {

GratitudeJournalWidget::GratitudeJournalWidget(GratitudeRepository* repo,
                                               SettingsRepository* settingsRepo,
                                               AIService* aiService,
                                               QWidget* parent)
    : QWidget(parent)
    , m_repo(repo)
    , m_settingsRepo(settingsRepo)
    , m_aiService(aiService) {
    loadPrompts();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    // Prompt card
    auto* promptCard = new QFrame(this);
    promptCard->setProperty("card", true);
    auto* promptLayout = new QVBoxLayout(promptCard);
    promptLayout->setContentsMargins(14, 12, 14, 12);
    promptLayout->setSpacing(8);

    auto* promptHeader = new QHBoxLayout();
    auto* promptTitle = new QLabel(tr("Today's Gratitude Prompt"), promptCard);
    QFont tf = promptTitle->font();
    tf.setBold(true);
    promptTitle->setFont(tf);

    m_timerLabel = new QLabel(tr("Session: 00:00"), promptCard);
    auto* nextPromptBtn = new QPushButton(tr("Next Prompt"), promptCard);

    promptHeader->addWidget(promptTitle);
    promptHeader->addStretch();
    promptHeader->addWidget(m_timerLabel);
    promptHeader->addSpacing(10);
    promptHeader->addWidget(nextPromptBtn);
    promptLayout->addLayout(promptHeader);

    m_promptLabel = new QLabel(promptCard);
    m_promptLabel->setWordWrap(true);
    QFont pf = m_promptLabel->font();
    pf.setPointSize(pf.pointSize() + 1);
    m_promptLabel->setFont(pf);
    promptLayout->addWidget(m_promptLabel);

    root->addWidget(promptCard);

    // Editor
    m_editor = new QPlainTextEdit(this);
    m_editor->setPlaceholderText(tr("Write freely about what you appreciate right now..."));
    m_editor->setMinimumHeight(110);
    root->addWidget(m_editor);

    // Actions row
    auto* actionBar = new QHBoxLayout();
    auto* saveBtn = new QPushButton(tr("Save Entry"), this);
    saveBtn->setProperty("primary", true);

    m_reflectBtn = new QPushButton(tr("Reflect"), this);
    ThemeService::setThemedIcon(m_reflectBtn, QStringLiteral(":/icons/ui/sparkle.svg"));
    m_reflectBtn->setIconSize(QSize(16, 16));
    m_reflectBtn->setToolTip(tr("Ask your local AI companion for a gentle reflection on this entry"));
    m_reflectBtn->setVisible(m_settingsRepo && m_settingsRepo->aiEnabled());

    actionBar->addWidget(saveBtn);
    actionBar->addWidget(m_reflectBtn);
    actionBar->addStretch();
    root->addLayout(actionBar);

    // Dismissible AI reflection card
    m_reflectionCard = new QFrame(this);
    m_reflectionCard->setObjectName(QStringLiteral("BannerSupport"));
    m_reflectionCard->setVisible(false);
    auto* reflLayout = new QVBoxLayout(m_reflectionCard);
    reflLayout->setContentsMargins(12, 10, 12, 10);
    reflLayout->setSpacing(8);

    m_reflectionLabel = new QLabel(m_reflectionCard);
    m_reflectionLabel->setWordWrap(true);
    reflLayout->addWidget(m_reflectionLabel);

    auto* reflBtnRow = new QHBoxLayout();
    m_saveReflectionBtn = new QPushButton(tr("Save reflection"), m_reflectionCard);
    m_saveReflectionBtn->setProperty("primary", true);
    auto* dismissBtn = new QPushButton(tr("Dismiss"), m_reflectionCard);
    reflBtnRow->addWidget(m_saveReflectionBtn);
    reflBtnRow->addWidget(dismissBtn);
    reflBtnRow->addStretch();
    reflLayout->addLayout(reflBtnRow);

    root->addWidget(m_reflectionCard);

    // Past entries list
    auto* historyTitle = new QLabel(tr("Recent Gratitude Entries"), this);
    historyTitle->setFont(tf);
    root->addWidget(historyTitle);

    m_historyList = new QListWidget(this);
    m_historyList->setWordWrap(true);
    root->addWidget(m_historyList, 1);

    // Pick initial daily prompt deterministically from current date
    if (!m_prompts.isEmpty()) {
        m_promptIndex = QDate::currentDate().dayOfYear() % m_prompts.size();
        m_promptLabel->setText(m_prompts.at(m_promptIndex));
    }

    m_sessionElapsed.start();
    m_tickTimer.setInterval(1000);
    connect(&m_tickTimer, &QTimer::timeout, this, [this]() {
        const int sec = static_cast<int>(m_sessionElapsed.elapsed() / 1000);
        m_timerLabel->setText(tr("Session: %1:%2")
                                  .arg(sec / 60, 2, 10, QLatin1Char('0'))
                                  .arg(sec % 60, 2, 10, QLatin1Char('0')));
    });
    m_tickTimer.start();

    connect(nextPromptBtn, &QPushButton::clicked, this, &GratitudeJournalWidget::nextPrompt);
    connect(saveBtn, &QPushButton::clicked, this, &GratitudeJournalWidget::saveEntry);
    connect(m_reflectBtn, &QPushButton::clicked, this, &GratitudeJournalWidget::requestReflection);
    connect(m_saveReflectionBtn, &QPushButton::clicked, this, &GratitudeJournalWidget::saveCurrentReflection);
    connect(dismissBtn, &QPushButton::clicked, this, [this]() {
        m_reflectionCard->setVisible(false);
    });

    if (m_settingsRepo) {
        connect(m_settingsRepo, &SettingsRepository::settingChanged, this, [this](const QString& key) {
            if (key == QStringLiteral("ai_enabled")) {
                m_reflectBtn->setVisible(m_settingsRepo->aiEnabled());
            }
        });
    }

    if (m_aiService) {
        connect(m_aiService,
                &AIService::reflectionFinished,
                this,
                [this](quint64 requestId, const QString& reflectionText, bool crisisDetected) {
                    if (requestId != m_pendingAiReqId) {
                        return;
                    }
                    m_pendingAiReqId = 0;
                    m_reflectBtn->setEnabled(true);
                    m_reflectBtn->setText(tr("Reflect"));

                    if (crisisDetected) {
                        emit supportResourcesRequested();
                    }

                    m_latestReflectionText = reflectionText.trimmed();
                    m_reflectionLabel->setText(m_latestReflectionText.isEmpty()
                                                   ? tr("No reflection generated.")
                                                   : m_latestReflectionText);
                    m_saveReflectionBtn->setVisible(m_lastSavedEntryId > 0 && !m_latestReflectionText.isEmpty());
                    m_saveReflectionBtn->setEnabled(true);
                    m_saveReflectionBtn->setText(tr("Save reflection"));
                    m_reflectionCard->setVisible(true);
                });

        connect(m_aiService,
                &AIService::requestFailed,
                this,
                [this](quint64 requestId, const QString& errorMessage) {
                    if (requestId != m_pendingAiReqId) {
                        return;
                    }
                    m_pendingAiReqId = 0;
                    m_reflectBtn->setEnabled(true);
                    m_reflectBtn->setText(tr("Reflect"));

                    m_latestReflectionText.clear();
                    m_reflectionLabel->setText(tr("Unable to reflect right now: %1").arg(errorMessage));
                    m_saveReflectionBtn->setVisible(false);
                    m_reflectionCard->setVisible(true);
                });
    }

    reloadHistory();
}

void GratitudeJournalWidget::reloadHistory() {
    if (m_reflectBtn) {
        m_reflectBtn->setVisible(m_settingsRepo && m_settingsRepo->aiEnabled());
    }
    if (!m_historyList) {
        return;
    }
    m_historyList->clear();
    if (!m_repo) {
        return;
    }

    const QVector<GratitudeEntry> entries = m_repo->fetchAll(100);
    for (const GratitudeEntry& e : entries) {
        const QDateTime localDt = utcMsToLocalDateTime(e.createdAt, e.tzOffsetMin);
        QString summary = QStringLiteral("%1  ·  %2\n%3")
                              .arg(localDt.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                   e.prompt,
                                   e.response);
        if (!e.reflection.trimmed().isEmpty()) {
            summary += QStringLiteral("\nReflection: %1").arg(e.reflection.trimmed());
        }
        auto* item = new QListWidgetItem(summary, m_historyList);
        item->setData(Qt::UserRole, e.id);
    }
}

void GratitudeJournalWidget::clearForLock() {
    m_pendingAiReqId = 0;
    m_lastSavedEntryId = 0;
    m_latestReflectionText.clear();
    if (m_editor) {
        m_editor->clear();
    }
    if (m_reflectionLabel) {
        m_reflectionLabel->clear();
    }
    if (m_reflectionCard) {
        m_reflectionCard->setVisible(false);
    }
    if (m_reflectBtn) {
        m_reflectBtn->setEnabled(true);
        m_reflectBtn->setText(tr("Reflect"));
    }
    if (m_historyList) {
        m_historyList->clear();
    }
}

void GratitudeJournalWidget::nextPrompt() {
    if (m_prompts.isEmpty()) {
        return;
    }
    m_promptIndex = (m_promptIndex + 1) % m_prompts.size();
    m_promptLabel->setText(m_prompts.at(m_promptIndex));
}

void GratitudeJournalWidget::saveEntry() {
    const QString text = m_editor->toPlainText().trimmed();
    if (text.isEmpty() || !m_repo) {
        return;
    }

    GratitudeEntry entry;
    entry.prompt = m_promptLabel->text();
    entry.response = text;
    entry.durationSec = static_cast<int>(m_sessionElapsed.elapsed() / 1000);
    entry.createdAt = currentUtcMs();
    entry.tzOffsetMin = currentTzOffsetMinutes();

    m_lastSavedEntryId = m_repo->insert(entry);
    m_editor->clear();
    m_sessionElapsed.restart();
    m_timerLabel->setText(tr("Session: 00:00"));

    if (m_reflectionCard->isVisible() && !m_latestReflectionText.isEmpty() && m_lastSavedEntryId > 0) {
        m_saveReflectionBtn->setVisible(true);
    }

    reloadHistory();
}

void GratitudeJournalWidget::requestReflection() {
    if (!m_aiService || !(m_settingsRepo && m_settingsRepo->aiEnabled())) {
        return;
    }

    QString noteText = m_editor->toPlainText().trimmed();
    if (noteText.isEmpty() && m_lastSavedEntryId > 0 && m_repo) {
        if (auto saved = m_repo->findById(m_lastSavedEntryId)) {
            noteText = saved->response.trimmed();
        }
    }
    if (noteText.isEmpty()) {
        m_reflectionLabel->setText(tr("Write or save a gratitude note first so I can reflect on it."));
        m_saveReflectionBtn->setVisible(false);
        m_reflectionCard->setVisible(true);
        return;
    }

    if (!m_aiService->isModelReadyOnDisk()) {
        m_reflectionLabel->setText(tr("Download an AI model in Settings to use local reflections."));
        m_saveReflectionBtn->setVisible(false);
        m_reflectionCard->setVisible(true);
        return;
    }

    m_reflectBtn->setEnabled(false);
    m_reflectBtn->setText(tr("Reflecting..."));
    m_pendingAiReqId = m_aiService->requestReflection(noteText, QStringLiteral("gratitude"));
    if (m_pendingAiReqId == 0) {
        m_reflectBtn->setEnabled(true);
        m_reflectBtn->setText(tr("Reflect"));
    }
}

void GratitudeJournalWidget::saveCurrentReflection() {
    if (!m_repo || m_lastSavedEntryId <= 0 || m_latestReflectionText.isEmpty()) {
        return;
    }
    if (m_repo->saveReflection(m_lastSavedEntryId, m_latestReflectionText)) {
        m_saveReflectionBtn->setEnabled(false);
        m_saveReflectionBtn->setText(tr("Saved"));
        reloadHistory();
    }
}

void GratitudeJournalWidget::loadPrompts() {
    m_prompts.clear();
    QFile f(QStringLiteral(":/content/gratitude_prompts.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isArray()) {
            const QJsonArray arr = doc.array();
            m_prompts.reserve(arr.size());
            for (const QJsonValue& val : arr) {
                const QString s = val.toString().trimmed();
                if (!s.isEmpty()) {
                    m_prompts.push_back(s);
                }
            }
        }
    }

    if (m_prompts.isEmpty()) {
        m_prompts = {
            tr("What is one small kindness you noticed today?"),
            tr("Name three things in your surroundings that bring you comfort."),
            tr("What is a personal strength you relied on recently?")
        };
    }
}

} // namespace moodboost
