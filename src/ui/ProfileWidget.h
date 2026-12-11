// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "ai/ModelManager.h"
#include "core/VaultService.h"
#include "repositories/AIChatRepository.h"
#include "repositories/SettingsRepository.h"
#include "services/IdleLockService.h"
#include "services/ReminderService.h"
#include "services/ThemeService.h"
#include "services/TorDaemonManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimeEdit>
#include <QWidget>

namespace moodboost {

class ProfileWidget : public QWidget {
    Q_OBJECT

public:
    explicit ProfileWidget(VaultService* vaultService,
                           SettingsRepository* settingsRepo,
                           AIChatRepository* aiChatRepo,
                           ThemeService* themeService,
                           ReminderService* reminderService,
                           IdleLockService* idleLockService,
                           ModelManager* modelManager,
                           AIService* aiService,
                           TorDaemonManager* torDaemonManager = nullptr,
                           QWidget* parent = nullptr);

    void loadSettingsIntoUi();
    void clearForLock();

signals:
    void aiEnabledChanged(bool enabled);
    void torChatEnabledChanged(bool enabled);
    void vaultWipedByUser();

private slots:
    void onSaveGeneralSettings();
    void onTestTorProxyClicked();
    void onOneClickTorSetupClicked();
    void onStopTorClicked();
    void onRemoveTorClicked();
    void onDownloadModelClicked();
    void onDeleteModelClicked();
    void onImportLocalGgufClicked();
    void onChangePassphraseClicked();
    void onExportBackupClicked();
    void onImportBackupClicked();
    void onSecureWipeClicked();
    void onShowAboutClicked();

private:
    void refreshModelStatusUi();
    void refreshTorDaemonStatusUi();

    VaultService* m_vaultService = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    AIChatRepository* m_aiChatRepo = nullptr;
    ThemeService* m_themeService = nullptr;
    ReminderService* m_reminderService = nullptr;
    IdleLockService* m_idleLockService = nullptr;
    ModelManager* m_modelManager = nullptr;
    AIService* m_aiService = nullptr;
    TorDaemonManager* m_torDaemonManager = nullptr;

    QLineEdit* m_displayNameEdit = nullptr;
    QComboBox* m_themeCombo = nullptr;
    QSlider* m_textScaleSlider = nullptr;
    QLabel* m_textScaleValueLbl = nullptr;
    QComboBox* m_languageCombo = nullptr;
    QComboBox* m_countryCombo = nullptr;

    QCheckBox* m_reminderCheck = nullptr;
    QTimeEdit* m_reminderTimeEdit = nullptr;
    QCheckBox* m_closeToTrayCheck = nullptr;
    QSpinBox* m_autoLockSpin = nullptr;
    QCheckBox* m_lockOnMinimizeCheck = nullptr;

    QCheckBox* m_onlineContentCheck = nullptr;
    QCheckBox* m_gameMoodTuningCheck = nullptr;

    QCheckBox* m_aiEnableCheck = nullptr;
    QComboBox* m_aiProfileCombo = nullptr;
    QCheckBox* m_aiSaveHistoryCheck = nullptr;
    QLabel* m_modelStatusLabel = nullptr;
    QProgressBar* m_modelDownloadBar = nullptr;
    QPushButton* m_downloadModelBtn = nullptr;
    QPushButton* m_cancelDownloadBtn = nullptr;
    QPushButton* m_deleteModelBtn = nullptr;

    QCheckBox* m_torChatEnableCheck = nullptr;
    QLineEdit* m_torSocksHostEdit = nullptr;
    QSpinBox* m_torSocksPortSpin = nullptr;
    QLineEdit* m_torOnionHostEdit = nullptr;
    QSpinBox* m_torOnionPortSpin = nullptr;
    QCheckBox* m_torUseTlsCheck = nullptr;
    QPushButton* m_testTorBtn = nullptr;
    QPushButton* m_oneClickTorBtn = nullptr;
    QPushButton* m_updateTorBtn = nullptr;
    QPushButton* m_cancelTorBtn = nullptr;
    QPushButton* m_stopTorBtn = nullptr;
    QPushButton* m_removeTorBtn = nullptr;
    QProgressBar* m_torSetupProgressBar = nullptr;
    QLabel* m_torProbeStatusLabel = nullptr;
};

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SettingsDialog(ProfileWidget* embeddedProfileSource,
                            VaultService* vaultService,
                            SettingsRepository* settingsRepo,
                            AIChatRepository* aiChatRepo,
                            ThemeService* themeService,
                            ReminderService* reminderService,
                            IdleLockService* idleLockService,
                            ModelManager* modelManager,
                            AIService* aiService,
                            TorDaemonManager* torDaemonManager = nullptr,
                            QWidget* parent = nullptr);

    ProfileWidget* profileView() const { return m_profileView; }

private:
    ProfileWidget* m_profileView = nullptr;
};

} // namespace moodboost
