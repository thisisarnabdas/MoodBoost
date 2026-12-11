// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "ai/ModelManager.h"
#include "core/VaultService.h"
#include "games/GamesWidget.h"
#include "repositories/AIChatRepository.h"
#include "repositories/AchievementRepository.h"
#include "repositories/ContentRepository.h"
#include "repositories/FeedbackRepository.h"
#include "repositories/GameStatsRepository.h"
#include "repositories/GratitudeRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"
#include "repositories/TaskRepository.h"
#include "services/AffirmationService.h"
#include "services/ArchiveService.h"
#include "services/IdleLockService.h"
#include "services/ReminderService.h"
#include "services/StreakService.h"
#include "services/ThemeService.h"
#include "services/TorChatService.h"
#include "services/TorDaemonManager.h"
#include "ui/AnalyticsWidget.h"
#include "ui/CompanionWidget.h"
#include "ui/HomeWidget.h"
#include "ui/LibraryWidget.h"
#include "ui/MoodJournalWidget.h"
#include "ui/ProfileWidget.h"
#include "ui/SplashWidget.h"
#include "ui/SupportWidget.h"
#include "ui/TasksWidget.h"
#include "ui/TorChatWidget.h"
#include "ui/UnlockWidget.h"
#include "ui/VaultSetupWidget.h"
#include "ui/WelcomeWidget.h"

#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QToolBar>
#include <QVector>
#include <memory>

namespace moodboost {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(VaultService* vaultService,
                        ThemeService* themeService,
                        QWidget* parent = nullptr);
    ~MainWindow() override;

    /// Runs startup SQLCipher self-check (`PRAGMA cipher_version`) and routes to Setup or Unlock (§2.1, §3).
    bool initializeStartupFlow();

public slots:
    void bringToFront();
    void executeLockSequence();
    void showSupportResourcesDialog();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void onVaultReady();
    void showWelcomeScreen();
    void onCreateNewVault();
    void onOpenExistingVault();
    void onOpenVaultAtPath(const QString& dbFilePath);
    void onCloseVault();
    void onExportVaultBackup();
    void onImportVaultBackup();
    void onCycleThemeClicked();
    void onSelectThemeMode(const QString& mode);
    void onOpenSettingsDialog();
    void onOpenFeedbackDialog();
    void onOpenAboutDialog();
    void showTransientBanner(const QString& message);

private:
    void executeShutdownSequence();
    void buildMenuBar();
    void buildMainToolBar();
    void buildMainContainer();
    void syncThemeMenuChecks();
    void updateUnlockedMenuState(bool unlocked);
    void updateCompanionNavVisibility();
    void updateTorChatNavVisibility();

    VaultService* m_vaultService = nullptr;
    ThemeService* m_themeService = nullptr;

    // Native KeePassXC-style menu bar actions
    QAction* m_closeVaultAction = nullptr;
    QAction* m_lockAction = nullptr;
    QAction* m_exportBackupAction = nullptr;
    QAction* m_importBackupAction = nullptr;
    QAction* m_settingsAction = nullptr;
    QAction* m_feedbackAction = nullptr;
    QAction* m_quickCheckInAction = nullptr;
    QAction* m_breathingAction = nullptr;
    QAction* m_gratitudeAction = nullptr;
    QActionGroup* m_themeActionGroup = nullptr;
    QAction* m_themeAutoAction = nullptr;
    QAction* m_themeLightAction = nullptr;
    QAction* m_themeDarkAction = nullptr;
    QVector<QAction*> m_navMenuActions;

    // Repositories (instantiated over `VaultService::database()`)
    std::unique_ptr<MoodRepository> m_moodRepo;
    std::unique_ptr<TaskRepository> m_taskRepo;
    std::unique_ptr<GratitudeRepository> m_gratitudeRepo;
    std::unique_ptr<FeedbackRepository> m_feedbackRepo;
    std::unique_ptr<ContentRepository> m_contentRepo;
    std::unique_ptr<GameStatsRepository> m_gameStatsRepo;
    std::unique_ptr<AchievementRepository> m_achievementRepo;
    std::unique_ptr<SettingsRepository> m_settingsRepo;
    std::unique_ptr<AIChatRepository> m_aiChatRepo;

    // Services & AI
    ArchiveService* m_archiveService = nullptr;
    AffirmationService* m_affirmationService = nullptr;
    StreakService* m_streakService = nullptr;
    ReminderService* m_reminderService = nullptr;
    IdleLockService* m_idleLockService = nullptr;
    ModelManager* m_modelManager = nullptr;
    AIService* m_aiService = nullptr;
    TorDaemonManager* m_torDaemonManager = nullptr;
    TorChatService* m_torChatService = nullptr;

    // Root stack: Splash -> Welcome -> Setup -> Unlock -> MainContainer
    QStackedWidget* m_rootStack = nullptr;
    SplashWidget* m_splashWidget = nullptr;
    WelcomeWidget* m_welcomeWidget = nullptr;
    VaultSetupWidget* m_setupWidget = nullptr;
    UnlockWidget* m_unlockWidget = nullptr;
    QWidget* m_mainContainer = nullptr;

    // MainContainer components
    QToolBar* m_topBar = nullptr;
    QFrame* m_notificationBanner = nullptr;
    QLabel* m_notificationBannerLabel = nullptr;
    QListWidget* m_navSidebar = nullptr;
    QStackedWidget* m_viewStack = nullptr;

    HomeWidget* m_homeWidget = nullptr;
    MoodJournalWidget* m_journalWidget = nullptr;
    AnalyticsWidget* m_analyticsWidget = nullptr;
    LibraryWidget* m_libraryWidget = nullptr;
    TasksWidget* m_tasksWidget = nullptr;
    GamesWidget* m_gamesWidget = nullptr;
    ProfileWidget* m_profileWidget = nullptr;
    CompanionWidget* m_companionWidget = nullptr;
    TorChatWidget* m_torChatWidget = nullptr;

    QSystemTrayIcon* m_trayIcon = nullptr;
    bool m_forceQuit = false;
    bool m_isShuttingDown = false;
};

} // namespace moodboost
