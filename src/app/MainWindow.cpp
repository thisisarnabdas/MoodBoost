// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/MainWindow.h"

#include "core/Database.h"
#include "ui/FeedbackDialog.h"
#include "ui/PlayerWidget.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmapCache>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>

namespace moodboost {

namespace {
constexpr int kHomeIndex = 0;
constexpr int kJournalIndex = 1;
constexpr int kAnalyticsIndex = 2;
constexpr int kLibraryIndex = 3;
constexpr int kTasksIndex = 4;
constexpr int kGamesIndex = 5;
constexpr int kCompanionIndex = 6;       // Above Anonymous Chat & Settings
constexpr int kTorChatIndex = 7;         // Optional Tor anonymous group chat (manual opt-in)
constexpr int kProfileSettingsIndex = 8;
} // namespace

MainWindow::MainWindow(VaultService* vaultService,
                       ThemeService* themeService,
                       QWidget* parent)
    : QMainWindow(parent)
    , m_vaultService(vaultService)
    , m_themeService(themeService)
{
    setWindowTitle(tr("MoodBoost"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/app_logo.png")));
    resize(1100, 720);
    setMinimumSize(840, 580);

    // Idle auto-lock service (§2.6)
    m_idleLockService = new IdleLockService(this);
    qApp->installEventFilter(m_idleLockService);
    connect(m_idleLockService, &IdleLockService::lockRequested, this, &MainWindow::executeLockSequence);

    // KeePassXC-style native Qt menu bar only (no cluttered top toolbar!)
    buildMenuBar();

    // Subtle KeePassXC-style native status bar at bottom
    statusBar()->showMessage(tr("Vault locked"));

    // System tray icon (generic notifications only, never sensitive data §4.4)
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        m_trayIcon = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/app_logo.png")), this);
        m_trayIcon->setToolTip(tr("MoodBoost"));

        auto* trayMenu = new QMenu(this);
        auto* showAct = trayMenu->addAction(tr("Open MoodBoost"));
        auto* lockAct = trayMenu->addAction(tr("Lock Vault"));
        trayMenu->addSeparator();
        auto* quitAct = trayMenu->addAction(tr("Quit"));

        connect(showAct, &QAction::triggered, this, &MainWindow::bringToFront);
        connect(lockAct, &QAction::triggered, this, &MainWindow::executeLockSequence);
        connect(quitAct, &QAction::triggered, this, [this]() {
            m_forceQuit = true;
            close();
        });

        connect(m_trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                bringToFront();
            }
        });

        m_trayIcon->setContextMenu(trayMenu);
        m_trayIcon->show();
    }

    // Root stack: Splash -> Setup -> Unlock -> MainContainer
    m_rootStack = new QStackedWidget(this);
    setCentralWidget(m_rootStack);

    m_splashWidget = new SplashWidget(m_rootStack);
    m_setupWidget = new VaultSetupWidget(m_vaultService, m_rootStack);
    m_unlockWidget = new UnlockWidget(m_vaultService, m_rootStack);

    m_rootStack->addWidget(m_splashWidget);
    m_rootStack->addWidget(m_setupWidget);
    m_rootStack->addWidget(m_unlockWidget);

    connect(m_setupWidget, &VaultSetupWidget::vaultCreated, this, &MainWindow::onVaultReady);
    connect(m_setupWidget, &VaultSetupWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);
    connect(m_unlockWidget, &UnlockWidget::unlocked, this, &MainWindow::onVaultReady);
    connect(m_unlockWidget, &UnlockWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);

    // Sync View -> Theme radio checkmarks silently (no disturbing theme notification banner!)
    if (m_themeService) {
        connect(m_themeService, &ThemeService::themeChanged, this,
                [this](bool, const QString&, bool) {
                    syncThemeMenuChecks();
                });
    }

    syncThemeMenuChecks();
    updateUnlockedMenuState(false);
}

MainWindow::~MainWindow()
{
    if (m_vaultService && m_vaultService->isUnlocked()) {
        executeLockSequence();
    }
}

void MainWindow::buildMenuBar()
{
    // 1. Vault Menu (mirrors KeePassXC "Database")
    auto* vaultMenu = menuBar()->addMenu(tr("&Vault"));

    m_lockAction = vaultMenu->addAction(QIcon(QStringLiteral(":/icons/lock.svg")), tr("&Lock Vault"));
    m_lockAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(m_lockAction, &QAction::triggered, this, &MainWindow::executeLockSequence);

    vaultMenu->addSeparator();

    m_settingsAction = vaultMenu->addAction(QIcon(QStringLiteral(":/icons/settings.svg")), tr("&Settings…"));
    m_settingsAction->setShortcut(QKeySequence::Preferences);
    connect(m_settingsAction, &QAction::triggered, this, &MainWindow::onOpenSettingsDialog);

    vaultMenu->addSeparator();

    auto* quitAct = vaultMenu->addAction(tr("&Quit"));
    quitAct->setShortcut(QKeySequence::Quit);
    connect(quitAct, &QAction::triggered, this, [this]() {
        m_forceQuit = true;
        close();
    });

    // 2. View Menu (Theme -> Automatic / Light / Dark + Navigation)
    auto* viewMenu = menuBar()->addMenu(tr("&View"));

    auto* themeSubMenu = viewMenu->addMenu(QIcon(QStringLiteral(":/icons/theme.svg")), tr("&Theme"));
    m_themeActionGroup = new QActionGroup(this);
    m_themeActionGroup->setExclusive(true);

    m_themeAutoAction = themeSubMenu->addAction(tr("&Automatic"));
    m_themeAutoAction->setCheckable(true);
    m_themeAutoAction->setData(QStringLiteral("system"));
    m_themeActionGroup->addAction(m_themeAutoAction);

    m_themeLightAction = themeSubMenu->addAction(tr("&Light"));
    m_themeLightAction->setCheckable(true);
    m_themeLightAction->setData(QStringLiteral("light"));
    m_themeActionGroup->addAction(m_themeLightAction);

    m_themeDarkAction = themeSubMenu->addAction(tr("&Dark"));
    m_themeDarkAction->setCheckable(true);
    m_themeDarkAction->setData(QStringLiteral("dark"));
    m_themeActionGroup->addAction(m_themeDarkAction);

    connect(m_themeActionGroup, &QActionGroup::triggered, this, [this](QAction* act) {
        if (act) {
            onSelectThemeMode(act->data().toString());
        }
    });

    viewMenu->addSeparator();

    const QList<QPair<QString, QString>> navEntries = {
        {tr("Home"), QStringLiteral("Ctrl+1")},
        {tr("Mood Journal"), QStringLiteral("Ctrl+2")},
        {tr("Analytics"), QStringLiteral("Ctrl+3")},
        {tr("Wellness Library"), QStringLiteral("Ctrl+4")},
        {tr("To-Do & Focus"), QStringLiteral("Ctrl+5")},
        {tr("Mindfulness & Games"), QStringLiteral("Ctrl+6")},
        {tr("AI Companion"), QStringLiteral("Ctrl+7")},
        {tr("Anonymous Chat (Tor)"), QStringLiteral("Ctrl+8")},
        {tr("Profile & Settings"), QStringLiteral("Ctrl+9")}
    };

    m_navMenuActions.clear();
    m_navMenuActions.reserve(navEntries.size());
    for (int i = 0; i < navEntries.size(); ++i) {
        auto* navAct = viewMenu->addAction(navEntries[i].first);
        navAct->setShortcut(QKeySequence(navEntries[i].second));
        connect(navAct, &QAction::triggered, this, [this, i]() {
            if (m_navSidebar && i < m_navSidebar->count() && !m_navSidebar->item(i)->isHidden()) {
                m_navSidebar->setCurrentRow(i);
            }
        });
        m_navMenuActions.append(navAct);
    }

    // 3. Tools Menu
    auto* toolsMenu = menuBar()->addMenu(tr("&Tools"));

    m_quickCheckInAction = toolsMenu->addAction(QIcon(QStringLiteral(":/icons/journal.svg")), tr("New Mood &Entry"));
    m_quickCheckInAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+N")));
    connect(m_quickCheckInAction, &QAction::triggered, this, [this]() {
        if (m_navSidebar) {
            m_navSidebar->setCurrentRow(kJournalIndex);
        }
    });

    m_breathingAction = toolsMenu->addAction(QIcon(QStringLiteral(":/icons/games.svg")), tr("&Breathing Exercise"));
    m_breathingAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));
    connect(m_breathingAction, &QAction::triggered, this, [this]() {
        if (m_navSidebar && m_gamesWidget) {
            m_navSidebar->setCurrentRow(kGamesIndex);
            m_gamesWidget->openBreathingTool();
        }
    });

    m_gratitudeAction = toolsMenu->addAction(tr("&Gratitude Journal"));
    m_gratitudeAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    connect(m_gratitudeAction, &QAction::triggered, this, [this]() {
        if (m_navSidebar && m_gamesWidget) {
            m_navSidebar->setCurrentRow(kGamesIndex);
            m_gamesWidget->openGratitudeTool();
        }
    });

    toolsMenu->addSeparator();
    toolsMenu->addAction(m_settingsAction);

    // 4. Help Menu (Support, Report a Bug / Feedback, About)
    auto* helpMenu = menuBar()->addMenu(tr("&Help"));

    auto* supportAct = helpMenu->addAction(QIcon(QStringLiteral(":/icons/help.svg")), tr("&Need Help? Support & Crisis Resources…"));
    supportAct->setShortcut(QKeySequence::HelpContents);
    connect(supportAct, &QAction::triggered, this, &MainWindow::showSupportResourcesDialog);

    m_feedbackAction = helpMenu->addAction(tr("&Report a Bug / Send Feedback…"));
    connect(m_feedbackAction, &QAction::triggered, this, &MainWindow::onOpenFeedbackDialog);

    helpMenu->addSeparator();

    auto* aboutAct = helpMenu->addAction(tr("&About MoodBoost & Licenses…"));
    connect(aboutAct, &QAction::triggered, this, &MainWindow::onOpenAboutDialog);
}

void MainWindow::buildMainToolBar()
{
    // Intentionally unused: top actions live cleanly in the KeePassXC-style native QMenuBar.
}

void MainWindow::syncThemeMenuChecks()
{
    if (!m_themeActionGroup) {
        return;
    }
    const QString mode = m_themeService ? m_themeService->currentPrefs().theme
                                        : (m_vaultService ? m_vaultService->readUiPrefs().theme : QStringLiteral("system"));
    if (mode == QLatin1String("light") && m_themeLightAction) {
        m_themeLightAction->setChecked(true);
    } else if (mode == QLatin1String("dark") && m_themeDarkAction) {
        m_themeDarkAction->setChecked(true);
    } else if (m_themeAutoAction) {
        m_themeAutoAction->setChecked(true);
    }
}

void MainWindow::updateUnlockedMenuState(bool unlocked)
{
    if (m_lockAction) m_lockAction->setEnabled(unlocked);
    if (m_settingsAction) m_settingsAction->setEnabled(unlocked);
    if (m_feedbackAction) m_feedbackAction->setEnabled(unlocked);
    if (m_quickCheckInAction) m_quickCheckInAction->setEnabled(unlocked);
    if (m_breathingAction) m_breathingAction->setEnabled(unlocked);
    if (m_gratitudeAction) m_gratitudeAction->setEnabled(unlocked);

    for (QAction* act : m_navMenuActions) {
        act->setEnabled(unlocked);
    }
}

bool MainWindow::initializeStartupFlow()
{
    m_rootStack->setCurrentWidget(m_splashWidget);
    m_splashWidget->setStatusMessage(tr("Verifying SQLCipher encryption..."));

    QString cipherVersion;
    if (!Database::verifySqlCipherLinked(&cipherVersion)) {
        QMessageBox::critical(
            this,
            tr("Encryption Verification Failed"),
            tr("MoodBoost could not verify SQLCipher database encryption (PRAGMA cipher_version failed). "
               "Startup has been aborted to protect your privacy."));
        return false;
    }

    const QString dbName = (m_vaultService && !m_vaultService->databaseFilePath().isEmpty())
                               ? QFileInfo(m_vaultService->databaseFilePath()).fileName()
                               : QStringLiteral("moodboost.db");
    if (m_vaultService && m_vaultService->vaultExists()) {
        m_unlockWidget->prepareForShow();
        m_rootStack->setCurrentWidget(m_unlockWidget);
        setWindowTitle(tr("%1 [Locked] - MoodBoost").arg(dbName));
    } else {
        m_setupWidget->resetForm();
        m_rootStack->setCurrentWidget(m_setupWidget);
        setWindowTitle(tr("New Vault - MoodBoost"));
    }
    updateUnlockedMenuState(false);
    statusBar()->showMessage(tr("Vault locked"));
    return true;
}

void MainWindow::bringToFront()
{
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::onVaultReady()
{
    if (!m_vaultService || !m_vaultService->isUnlocked()) {
        return;
    }

    if (!m_moodRepo) {
        Database& db = m_vaultService->database();
        m_moodRepo = std::make_unique<MoodRepository>(db);
        m_taskRepo = std::make_unique<TaskRepository>(db);
        m_gratitudeRepo = std::make_unique<GratitudeRepository>(db);
        m_feedbackRepo = std::make_unique<FeedbackRepository>(db);
        m_contentRepo = std::make_unique<ContentRepository>(db);
        m_gameStatsRepo = std::make_unique<GameStatsRepository>(db);
        m_achievementRepo = std::make_unique<AchievementRepository>(db);
        m_settingsRepo = std::make_unique<SettingsRepository>(db);
        m_aiChatRepo = std::make_unique<AIChatRepository>(db);

        m_archiveService = new ArchiveService(this);
        m_affirmationService = new AffirmationService(this);
        m_streakService = new StreakService(this);
        m_reminderService = new ReminderService(this);
        m_modelManager = new ModelManager(m_vaultService->dataDirectory(), this);
        m_aiService = new AIService(m_modelManager, this);
        m_torDaemonManager = new TorDaemonManager(m_vaultService->dataDirectory(), this);
        m_torChatService = new TorChatService(this);

        connect(m_reminderService, &ReminderService::inAppReminderBannerRequested, this,
                [this](const QString& msg) {
                    showTransientBanner(msg);
                    QApplication::alert(this);
                });
    }

    m_reminderService->setSettingsRepository(m_settingsRepo.get());
    m_reminderService->setTrayIcon(m_trayIcon);
    m_reminderService->start();
    m_reminderService->checkNow();

    m_idleLockService->setTimeoutMinutes(m_settingsRepo->autoLockMinutes());
    m_idleLockService->setLockOnMinimize(m_settingsRepo->lockOnMinimize());
    m_idleLockService->setArmed(true);

    // If configured AI profile isn't installed on disk, automatically align to an installed model (e.g. Lite)
    QString activeProfile = m_settingsRepo->aiModelProfile();
    if (m_modelManager && !m_modelManager->isModelInstalled(activeProfile)) {
        for (const auto& p : m_modelManager->availableProfiles()) {
            if (m_modelManager->isModelInstalled(p.id)) {
                activeProfile = p.id;
                m_settingsRepo->setAiModelProfile(p.id);
                break;
            }
        }
    }
    m_aiService->setActiveProfileId(activeProfile);
    m_aiService->setEnabled(m_settingsRepo->aiEnabled());
    if (m_torChatService) {
        m_torChatService->setEnabled(m_settingsRepo->torChatEnabled());
    }

    m_contentRepo->purgeExpired();

    if (m_themeService) {
        m_themeService->applyUiPrefs(m_vaultService->readUiPrefs(), false);
    }

    if (!m_mainContainer) {
        buildMainContainer();
        m_rootStack->addWidget(m_mainContainer);
    }

    m_homeWidget->refreshDashboard();
    m_journalWidget->refreshView();
    m_analyticsWidget->refreshAnalytics();
    m_libraryWidget->refreshLibrary();
    m_tasksWidget->refreshTasks();
    m_gamesWidget->refreshState();
    m_companionWidget->refreshConversations();
    m_profileWidget->loadSettingsIntoUi();

    updateUnlockedMenuState(true);
    updateCompanionNavVisibility();
    updateTorChatNavVisibility();
    syncThemeMenuChecks();
    m_navSidebar->setCurrentRow(kHomeIndex);
    m_viewStack->setCurrentIndex(kHomeIndex);
    m_rootStack->setCurrentWidget(m_mainContainer);
    const QString dbName = !m_vaultService->databaseFilePath().isEmpty()
                               ? QFileInfo(m_vaultService->databaseFilePath()).fileName()
                               : QStringLiteral("moodboost.db");
    setWindowTitle(tr("%1 - MoodBoost").arg(dbName));
    statusBar()->showMessage(tr("Vault unlocked — AES-256 SQLCipher"));
}

void MainWindow::buildMainContainer()
{
    m_mainContainer = new QWidget(m_rootStack);
    auto* root = new QVBoxLayout(m_mainContainer);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Transient notification banner (used ONLY for check-in reminders / focus completion, NEVER theme changes)
    m_notificationBanner = new QFrame(m_mainContainer);
    m_notificationBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_notificationBanner->hide();
    auto* nbLayout = new QHBoxLayout(m_notificationBanner);
    nbLayout->setContentsMargins(14, 6, 14, 6);
    nbLayout->setSpacing(10);
    m_notificationBannerLabel = new QLabel(m_notificationBanner);
    m_notificationBannerLabel->setWordWrap(true);
    nbLayout->addWidget(m_notificationBannerLabel, 1);
    auto* dismissNbBtn = new QPushButton(tr("Dismiss"), m_notificationBanner);
    dismissNbBtn->setAccessibleName(tr("Dismiss notification banner"));
    connect(dismissNbBtn, &QPushButton::clicked, m_notificationBanner, &QFrame::hide);
    nbLayout->addWidget(dismissNbBtn);
    root->addWidget(m_notificationBanner);

    // KeePassXC-style horizontal QSplitter: resizable left pane + right workspace
    auto* splitter = new QSplitter(Qt::Horizontal, m_mainContainer);
    splitter->setChildrenCollapsible(false);

    m_navSidebar = new QListWidget(splitter);
    m_navSidebar->setObjectName(QStringLiteral("NavSidebar"));
    m_navSidebar->setMinimumWidth(180);
    m_navSidebar->setMaximumWidth(280);
    m_navSidebar->setSpacing(1);
    m_navSidebar->setIconSize(QSize(16, 16));
    m_navSidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_navSidebar->setAccessibleName(tr("Main navigation sidebar"));

    // Order: AI Companion is cleanly ABOVE Profile & Settings
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/home.svg")), tr("Home")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/journal.svg")), tr("Mood Journal")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/analytics.svg")), tr("Analytics")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/library.svg")), tr("Wellness Library")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/tasks.svg")), tr("To-Do & Focus")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/games.svg")), tr("Mindfulness & Games")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/companion.svg")), tr("AI Companion")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/companion.svg")), tr("Anonymous Chat (Tor)")));
    m_navSidebar->addItem(new QListWidgetItem(QIcon(QStringLiteral(":/icons/profile.svg")), tr("Profile & Settings")));

    m_viewStack = new QStackedWidget(splitter);

    m_homeWidget = new HomeWidget(
        m_moodRepo.get(), m_settingsRepo.get(), m_achievementRepo.get(),
        m_affirmationService, m_streakService, m_aiService, m_viewStack);
    m_journalWidget = new MoodJournalWidget(
        m_moodRepo.get(), m_settingsRepo.get(), m_aiService, m_viewStack);
    m_analyticsWidget = new AnalyticsWidget(
        m_moodRepo.get(), m_achievementRepo.get(), m_streakService, m_viewStack);
    m_libraryWidget = new LibraryWidget(
        m_contentRepo.get(), m_moodRepo.get(), m_settingsRepo.get(),
        m_archiveService, m_aiService, m_viewStack);
    m_tasksWidget = new TasksWidget(m_taskRepo.get(), m_viewStack);
    m_gamesWidget = new GamesWidget(
        m_moodRepo.get(), m_gratitudeRepo.get(), m_gameStatsRepo.get(),
        m_achievementRepo.get(), m_settingsRepo.get(), m_aiService, m_viewStack);
    m_companionWidget = new CompanionWidget(
        m_aiChatRepo.get(), m_moodRepo.get(), m_settingsRepo.get(),
        m_modelManager, m_aiService, m_viewStack);
    m_torChatWidget = new TorChatWidget(
        m_settingsRepo.get(), m_torChatService, m_torDaemonManager, m_viewStack);
    m_profileWidget = new ProfileWidget(
        m_vaultService, m_settingsRepo.get(), m_aiChatRepo.get(),
        m_themeService, m_reminderService, m_idleLockService,
        m_modelManager, m_aiService, m_torDaemonManager, m_viewStack);

    m_viewStack->addWidget(m_homeWidget);            // 0
    m_viewStack->addWidget(m_journalWidget);         // 1
    m_viewStack->addWidget(m_analyticsWidget);       // 2
    m_viewStack->addWidget(m_libraryWidget);         // 3
    m_viewStack->addWidget(m_tasksWidget);           // 4
    m_viewStack->addWidget(m_gamesWidget);           // 5
    m_viewStack->addWidget(m_companionWidget);       // 6 (above Settings)
    m_viewStack->addWidget(m_torChatWidget);         // 7 (manual opt-in Tor group chat)
    m_viewStack->addWidget(m_profileWidget);         // 8

    splitter->addWidget(m_navSidebar);
    splitter->addWidget(m_viewStack);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({210, 890});
    root->addWidget(splitter, 1);

    connect(m_navSidebar, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= m_viewStack->count()) {
            return;
        }
        m_viewStack->setCurrentIndex(row);
        switch (row) {
        case kHomeIndex: m_homeWidget->refreshDashboard(); break;
        case kJournalIndex: m_journalWidget->refreshView(); break;
        case kAnalyticsIndex: m_analyticsWidget->refreshAnalytics(); break;
        case kLibraryIndex: m_libraryWidget->refreshLibrary(); break;
        case kTasksIndex: m_tasksWidget->refreshTasks(); break;
        case kGamesIndex: m_gamesWidget->refreshState(); break;
        case kCompanionIndex: m_companionWidget->refreshConversations(); break;
        case kTorChatIndex: m_torChatWidget->onViewActivated(); break;
        case kProfileSettingsIndex: m_profileWidget->loadSettingsIntoUi(); break;
        default: break;
        }
    });

    connect(m_homeWidget, &HomeWidget::navigateToTasksRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kTasksIndex);
    });
    connect(m_homeWidget, &HomeWidget::navigateToCalmingAudioRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kLibraryIndex);
        m_libraryWidget->filterToAudio();
    });
    connect(m_homeWidget, &HomeWidget::navigateToGamesRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kGamesIndex);
    });
    connect(m_homeWidget, &HomeWidget::navigateToBreathingRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kGamesIndex);
        m_gamesWidget->openBreathingTool();
    });
    connect(m_homeWidget, &HomeWidget::navigateToSupportRequested, this, &MainWindow::showSupportResourcesDialog);

    connect(m_journalWidget, &MoodJournalWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);
    connect(m_gamesWidget, &GamesWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);
    connect(m_companionWidget, &CompanionWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);
    connect(m_companionWidget, &CompanionWidget::openAiSettingsRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kProfileSettingsIndex);
    });
    connect(m_torChatWidget, &TorChatWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);
    connect(m_torChatWidget, &TorChatWidget::openTorSettingsRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kProfileSettingsIndex);
    });

    connect(m_tasksWidget, &TasksWidget::focusPhaseCompleted, this, [this](const QString& msg) {
        showTransientBanner(msg);
        if (m_trayIcon && m_trayIcon->isVisible() && m_settingsRepo && m_settingsRepo->notificationsEnabled()) {
            m_trayIcon->showMessage(tr("MoodBoost Focus"), msg, QSystemTrayIcon::Information, 5000);
        }
    });

    connect(m_profileWidget, &ProfileWidget::aiEnabledChanged, this, [this](bool) {
        updateCompanionNavVisibility();
    });
    connect(m_profileWidget, &ProfileWidget::torChatEnabledChanged, this, [this](bool enabled) {
        if (m_torChatService) {
            m_torChatService->setEnabled(enabled);
        }
        if (!enabled) {
            if (m_torChatWidget) {
                m_torChatWidget->clearForLock();
            }
            if (m_torDaemonManager) {
                m_torDaemonManager->stopDaemon();
            }
        }
        updateTorChatNavVisibility();
    });
    connect(m_profileWidget, &ProfileWidget::vaultWipedByUser, this, [this]() {
        executeLockSequence();
    });
}

void MainWindow::updateCompanionNavVisibility()
{
    if (!m_navSidebar) {
        return;
    }
    const bool showCompanion = m_settingsRepo && m_settingsRepo->aiEnabled();
    if (QListWidgetItem* item = m_navSidebar->item(kCompanionIndex)) {
        item->setHidden(!showCompanion);
    }
    if (m_navMenuActions.size() > kCompanionIndex) {
        m_navMenuActions[kCompanionIndex]->setVisible(showCompanion);
    }
    if (!showCompanion && m_viewStack && m_viewStack->currentIndex() == kCompanionIndex) {
        m_navSidebar->setCurrentRow(kHomeIndex);
    }
}

void MainWindow::updateTorChatNavVisibility()
{
    if (!m_navSidebar) {
        return;
    }
    const bool showTorChat = m_settingsRepo && m_settingsRepo->torChatEnabled();
    if (QListWidgetItem* item = m_navSidebar->item(kTorChatIndex)) {
        item->setHidden(!showTorChat);
    }
    if (m_navMenuActions.size() > kTorChatIndex) {
        m_navMenuActions[kTorChatIndex]->setVisible(showTorChat);
    }
    if (!showTorChat && m_viewStack && m_viewStack->currentIndex() == kTorChatIndex) {
        m_navSidebar->setCurrentRow(kHomeIndex);
    }
}

void MainWindow::executeLockSequence()
{
    // Strict §2.6 lock sequence:
    // 1. Stop media playback
    if (m_libraryWidget) {
        if (auto* player = m_libraryWidget->findChild<PlayerWidget*>()) {
            player->stopAndClear();
        }
    }

    // 2. Cancel AI generation & clear llama.cpp KV cache/model from RAM
    if (m_aiService) {
        m_aiService->cancelAndClearMemory();
    }

    // 3. Abort active ArchiveService requests & disconnect Tor anonymous chat immediately
    if (m_archiveService) {
        m_archiveService->abortAll();
    }
    if (m_torChatService) {
        m_torChatService->disconnectAndClear();
    }
    if (m_torDaemonManager) {
        m_torDaemonManager->cancelSetup();
        m_torDaemonManager->stopDaemon();
    }

    // 4. Clear QPixmapCache (online thumbnails)
    QPixmapCache::clear();

    // 5. Clear all UI models and in-memory widgets
    if (m_homeWidget) m_homeWidget->clearForLock();
    if (m_journalWidget) m_journalWidget->clearForLock();
    if (m_analyticsWidget) m_analyticsWidget->clearForLock();
    if (m_libraryWidget) m_libraryWidget->clearForLock();
    if (m_tasksWidget) m_tasksWidget->clearForLock();
    if (m_gamesWidget) m_gamesWidget->clearForLock();
    if (m_profileWidget) m_profileWidget->clearForLock();
    if (m_companionWidget) m_companionWidget->clearForLock();
    if (m_torChatWidget) m_torChatWidget->clearForLock();

    // 6. Stop timers & disarm idle lock
    if (m_reminderService) {
        m_reminderService->stop();
    }
    if (m_idleLockService) {
        m_idleLockService->setArmed(false);
    }

    // 7. Lock vault (commits & closes DB, scrubs 256-bit key material)
    if (m_vaultService) {
        m_vaultService->lockVault();
    }

    updateUnlockedMenuState(false);
    statusBar()->showMessage(tr("Vault locked"));

    // 8. Switch to Unlock (or Setup if vault was wiped)
    const QString dbName = (m_vaultService && !m_vaultService->databaseFilePath().isEmpty())
                               ? QFileInfo(m_vaultService->databaseFilePath()).fileName()
                               : QStringLiteral("moodboost.db");
    if (m_vaultService && m_vaultService->vaultExists()) {
        m_unlockWidget->prepareForShow();
        m_rootStack->setCurrentWidget(m_unlockWidget);
        setWindowTitle(tr("%1 [Locked] - MoodBoost").arg(dbName));
    } else {
        m_setupWidget->resetForm();
        m_rootStack->setCurrentWidget(m_setupWidget);
        setWindowTitle(tr("New Vault - MoodBoost"));
    }
}

void MainWindow::showSupportResourcesDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Support & Crisis Resources"));
    dlg.resize(560, 560);
    auto* layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(0, 0, 0, 12);

    auto* support = new SupportWidget(m_settingsRepo.get(), &dlg);
    layout->addWidget(support, 1);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    box->setContentsMargins(16, 0, 16, 0);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);

    dlg.exec();
}

void MainWindow::onSelectThemeMode(const QString& mode)
{
    if (!m_vaultService || !m_themeService) {
        return;
    }
    VaultUiPrefs prefs = m_vaultService->readUiPrefs();
    prefs.theme = mode;
    m_vaultService->updateUiPrefs(prefs);
    m_themeService->applyUiPrefs(prefs, false);
    if (m_profileWidget && m_vaultService->isUnlocked()) {
        m_profileWidget->loadSettingsIntoUi();
    }
}

void MainWindow::onCycleThemeClicked()
{
    if (!m_vaultService) {
        return;
    }
    const VaultUiPrefs prefs = m_vaultService->readUiPrefs();
    if (prefs.theme == QStringLiteral("system")) {
        onSelectThemeMode(QStringLiteral("light"));
    } else if (prefs.theme == QStringLiteral("light")) {
        onSelectThemeMode(QStringLiteral("dark"));
    } else {
        onSelectThemeMode(QStringLiteral("system"));
    }
}

void MainWindow::onOpenSettingsDialog()
{
    if (!m_vaultService || !m_vaultService->isUnlocked()) {
        return;
    }
    SettingsDialog dlg(
        m_profileWidget,
        m_vaultService,
        m_settingsRepo.get(),
        m_aiChatRepo.get(),
        m_themeService,
        m_reminderService,
        m_idleLockService,
        m_modelManager,
        m_aiService,
        m_torDaemonManager,
        this);
    dlg.exec();
}

void MainWindow::onOpenFeedbackDialog()
{
    if (!m_vaultService || !m_vaultService->isUnlocked() || !m_feedbackRepo) {
        QMessageBox::information(this, tr("Unlock Required"), tr("Please unlock your vault to save or manage feedback."));
        return;
    }
    FeedbackDialog dlg(m_feedbackRepo.get(), this);
    dlg.exec();
}

void MainWindow::onOpenAboutDialog()
{
    QMessageBox::about(
        this,
        tr("About MoodBoost"),
        tr("<h3>MoodBoost 2.0.0</h3>"
           "<p>Private, encrypted offline-first mood tracker, wellness library, task manager, and optional local AI companion.</p>"
           "<p><b>License:</b> GNU General Public License v3.0 or later (GPL-3.0-or-later).</p>"
           "<p><b>Third-Party Notices:</b><br>"
           "• Qt 6 (LGPLv3 / GPLv3)<br>"
           "• SQLCipher &amp; SQLiteCpp (BSD / MIT)<br>"
           "• Botan Cryptography Library (BSD-2-Clause)<br>"
           "• llama.cpp / GGML (MIT)<br>"
           "• Optional online media via archive.org</p>"));
}

void MainWindow::showTransientBanner(const QString& message)
{
    if (!m_notificationBanner || !m_notificationBannerLabel) {
        return;
    }
    m_notificationBannerLabel->setText(message);
    m_notificationBanner->show();
    QTimer::singleShot(4500, m_notificationBanner, &QFrame::hide);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!m_forceQuit && m_vaultService && m_vaultService->isUnlocked()
        && m_settingsRepo && m_settingsRepo->closeToTray()
        && m_trayIcon && m_trayIcon->isVisible()) {
        hide();
        event->ignore();
        return;
    }

    if (m_vaultService && m_vaultService->isUnlocked()) {
        executeLockSequence();
    }
    event->accept();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && isMinimized()) {
        if (m_vaultService && m_vaultService->isUnlocked()
            && m_idleLockService && m_idleLockService->lockOnMinimize()) {
            executeLockSequence();
        }
    }
}

} // namespace moodboost
