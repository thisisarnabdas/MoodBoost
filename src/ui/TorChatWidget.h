// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "repositories/SettingsRepository.h"
#include "services/TorChatService.h"
#include "services/TorDaemonManager.h"

#include <QAbstractListModel>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>
#include <QWidget>

namespace moodboost {

class TorChatMessageListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        KindRole = Qt::UserRole + 1,
        SenderRole,
        ContentRole,
        TimestampRole
    };

    explicit TorChatMessageListModel(QObject* parent = nullptr);

    void appendMessage(const TorChatMessage& msg);
    void clear();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    QVector<TorChatMessage> m_messages;
};

class TorChatWidget : public QWidget {
    Q_OBJECT

public:
    explicit TorChatWidget(SettingsRepository* settingsRepo,
                           TorChatService* torChatService,
                           TorDaemonManager* torDaemonManager,
                           QWidget* parent = nullptr);

    /// Called when the user navigates to the Anonymous Chat view; auto-connects & auto-joins if enabled.
    void onViewActivated();

    /// Disconnects immediately and clears all in-memory messages & participants on Vault Lock.
    void clearForLock();

signals:
    void supportResourcesRequested();
    void openTorSettingsRequested();

private slots:
    void onConnectToggleClicked();
    void onOneClickTorSetupClicked();
    void onRotateAliasClicked();
    void onSendClicked();
    void onServiceStateChanged(moodboost::TorChatService::ConnectionState state, const QString& detail);
    void onParticipantsChanged(const QStringList& participants);
    void onTorDaemonStateChanged(moodboost::TorDaemonManager::State state, const QString& detail);

private:
    void connectUsingSettings();
    void updateControlsForState(TorChatService::ConnectionState state, const QString& detail);

    SettingsRepository* m_settingsRepo = nullptr;
    TorChatService* m_torChatService = nullptr;
    TorDaemonManager* m_torDaemonManager = nullptr;

    QFrame* m_crisisSupportCard = nullptr;
    QFrame* m_torErrorBanner = nullptr;
    QLabel* m_torErrorLabel = nullptr;
    QPushButton* m_oneClickTorBtn = nullptr;

    QFrame* m_torProgressBanner = nullptr;
    QLabel* m_torProgressLabel = nullptr;
    QProgressBar* m_torProgressBar = nullptr;
    QPushButton* m_cancelTorSetupBtn = nullptr;
    bool m_connectAfterTorReady = false;

    QLabel* m_statusLabel = nullptr;
    QLabel* m_aliasLabel = nullptr;
    QPushButton* m_connectBtn = nullptr;
    QPushButton* m_newAliasBtn = nullptr;
    QLabel* m_peersHeaderLabel = nullptr;

    TorChatMessageListModel* m_messageModel = nullptr;
    QListView* m_chatView = nullptr;
    QListWidget* m_peersList = nullptr;
    QLineEdit* m_inputEdit = nullptr;
    QPushButton* m_sendBtn = nullptr;
};

} // namespace moodboost
