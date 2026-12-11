// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "ai/ModelManager.h"
#include "repositories/AIChatRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"

#include <QAbstractListModel>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QVector>
#include <QWidget>

namespace moodboost {

class ChatBubbleListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        RoleNameRole = Qt::UserRole + 1,
        ContentRole,
        TimestampRole
    };

    explicit ChatBubbleListModel(QObject* parent = nullptr);

    void setMessages(const QVector<AIMessage>& messages);
    void appendMessage(const AIMessage& msg);
    void updateLastAssistantContent(const QString& content);
    void clear();

    const QVector<AIMessage>& messages() const { return m_messages; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    QVector<AIMessage> m_messages;
};

class CompanionWidget : public QWidget {
    Q_OBJECT

public:
    explicit CompanionWidget(AIChatRepository* chatRepo,
                             MoodRepository* moodRepo,
                             SettingsRepository* settingsRepo,
                             ModelManager* modelManager,
                             AIService* aiService,
                             QWidget* parent = nullptr);

    void refreshConversations();
    void clearForLock();

signals:
    void supportResourcesRequested();
    void openAiSettingsRequested();

private slots:
    void onNewConversation();
    void onRenameConversation();
    void onDeleteConversation();
    void onConversationSelected(int row);
    void onSendClicked();
    void onStopClicked();

private:
    void updateModelAvailabilityBanner();

    AIChatRepository* m_chatRepo = nullptr;
    MoodRepository* m_moodRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    ModelManager* m_modelManager = nullptr;
    AIService* m_aiService = nullptr;

    QFrame* m_crisisSupportCard = nullptr;
    QFrame* m_modelMissingBanner = nullptr;
    QListWidget* m_convList = nullptr;
    ChatBubbleListModel* m_bubbleModel = nullptr;
    QListView* m_chatView = nullptr;
    QLineEdit* m_inputEdit = nullptr;
    QPushButton* m_sendBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;

    QVector<AIConversation> m_conversations;
    qint64 m_activeConvId = 0;
    quint64 m_activeReqId = 0;
    QVector<AIMessage> m_ephemeralHistory; // RAM-only mode when `ai_save_history` is off (§4.12)
};

} // namespace moodboost
