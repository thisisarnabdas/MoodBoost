// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/MainWindow.h"

#include "core/Database.h"
#include "core/SecureBuffer.h"
#include "ui/FeedbackDialog.h"
#include "ui/PassphraseInputWidget.h"
#include "ui/PlayerWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmapCache>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QSysInfo>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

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
    setWindowTitle(tr("Moodboost"));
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
        m_trayIcon->setToolTip(tr("Moodboost"));

        auto* trayMenu = new QMenu(this);
        auto* showAct = trayMenu->addAction(tr("Open Moodboost"));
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

    // Root stack: Splash -> Welcome -> Setup -> Unlock -> MainContainer
    m_rootStack = new QStackedWidget(this);
    setCentralWidget(m_rootStack);

    m_splashWidget = new SplashWidget(m_rootStack);
    m_welcomeWidget = new WelcomeWidget(m_vaultService, m_rootStack);
    m_setupWidget = new VaultSetupWidget(m_vaultService, m_rootStack);
    m_unlockWidget = new UnlockWidget(m_vaultService, m_rootStack);

    m_rootStack->addWidget(m_splashWidget);
    m_rootStack->addWidget(m_welcomeWidget);
    m_rootStack->addWidget(m_setupWidget);
    m_rootStack->addWidget(m_unlockWidget);

    connect(m_welcomeWidget, &WelcomeWidget::createNewVaultRequested, this, &MainWindow::onCreateNewVault);
    connect(m_welcomeWidget, &WelcomeWidget::openExistingVaultRequested, this, &MainWindow::onOpenExistingVault);
    connect(m_welcomeWidget, &WelcomeWidget::importBackupRequested, this, &MainWindow::onImportVaultBackup);
    connect(m_welcomeWidget, &WelcomeWidget::openRecentVaultRequested, this, &MainWindow::onOpenVaultAtPath);

    connect(m_setupWidget, &VaultSetupWidget::vaultCreated, this, &MainWindow::onVaultReady);
    connect(m_setupWidget, &VaultSetupWidget::closeSetupRequested, this, &MainWindow::showWelcomeScreen);
    connect(m_setupWidget, &VaultSetupWidget::supportResourcesRequested, this, &MainWindow::showSupportResourcesDialog);

    connect(m_unlockWidget, &UnlockWidget::unlocked, this, &MainWindow::onVaultReady);
    connect(m_unlockWidget, &UnlockWidget::closeVaultRequested, this, &MainWindow::showWelcomeScreen);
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
    if (!m_isShuttingDown) {
        executeShutdownSequence();
    }
}

void MainWindow::buildMenuBar()
{
    // 1. Vault Menu (mirrors KeePassXC "Database" menu)
    auto* vaultMenu = menuBar()->addMenu(tr("&Vault"));

    auto* newVaultAct = vaultMenu->addAction(tr("&New Vault…"));
    newVaultAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(newVaultAct, &QAction::triggered, this, &MainWindow::onCreateNewVault);

    auto* openVaultAct = vaultMenu->addAction(tr("&Open Existing Vault…"));
    openVaultAct->setShortcut(QKeySequence::Open);
    connect(openVaultAct, &QAction::triggered, this, &MainWindow::onOpenExistingVault);

    m_closeVaultAction = vaultMenu->addAction(tr("&Close Vault"));
    m_closeVaultAction->setShortcut(QKeySequence::Close);
    connect(m_closeVaultAction, &QAction::triggered, this, &MainWindow::onCloseVault);

    m_lockAction = vaultMenu->addAction(tr("&Lock Vault"));
    ThemeService::setThemedIcon(m_lockAction, QStringLiteral(":/icons/lock.svg"));
    m_lockAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(m_lockAction, &QAction::triggered, this, &MainWindow::executeLockSequence);

    vaultMenu->addSeparator();

    m_exportBackupAction = vaultMenu->addAction(tr("&Export Vault Backup (.mbbackup)…"));
    connect(m_exportBackupAction, &QAction::triggered, this, &MainWindow::onExportVaultBackup);

    m_importBackupAction = vaultMenu->addAction(tr("&Import Vault Backup (.mbbackup)…"));
    connect(m_importBackupAction, &QAction::triggered, this, &MainWindow::onImportVaultBackup);

    vaultMenu->addSeparator();

    m_settingsAction = vaultMenu->addAction(tr("&Settings…"));
    ThemeService::setThemedIcon(m_settingsAction, QStringLiteral(":/icons/settings.svg"));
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

    auto* themeSubMenu = viewMenu->addMenu(tr("&Theme"));
    ThemeService::setThemedIcon(themeSubMenu->menuAction(), QStringLiteral(":/icons/theme.svg"));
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

    m_quickCheckInAction = toolsMenu->addAction(tr("New Mood &Entry"));
    ThemeService::setThemedIcon(m_quickCheckInAction, QStringLiteral(":/icons/journal.svg"));
    m_quickCheckInAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+N")));
    connect(m_quickCheckInAction, &QAction::triggered, this, [this]() {
        if (m_navSidebar) {
            m_navSidebar->setCurrentRow(kJournalIndex);
        }
    });

    m_breathingAction = toolsMenu->addAction(tr("&Breathing Exercise"));
    ThemeService::setThemedIcon(m_breathingAction, QStringLiteral(":/icons/games.svg"));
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

    auto* supportAct = helpMenu->addAction(tr("&Need Help? Support & Crisis Resources…"));
    ThemeService::setThemedIcon(supportAct, QStringLiteral(":/icons/help.svg"));
    supportAct->setShortcut(QKeySequence::HelpContents);
    connect(supportAct, &QAction::triggered, this, &MainWindow::showSupportResourcesDialog);

    m_feedbackAction = helpMenu->addAction(tr("&Report a Bug / Send Feedback…"));
    connect(m_feedbackAction, &QAction::triggered, this, &MainWindow::onOpenFeedbackDialog);

    helpMenu->addSeparator();

    auto* aboutAct = helpMenu->addAction(tr("&About Moodboost…"));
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
    if (m_closeVaultAction) {
        const bool onVaultScreen = unlocked
                                   || (m_rootStack && (m_rootStack->currentWidget() == m_unlockWidget
                                                       || m_rootStack->currentWidget() == m_setupWidget));
        m_closeVaultAction->setEnabled(onVaultScreen);
    }
    if (m_lockAction) m_lockAction->setEnabled(unlocked);
    if (m_exportBackupAction) m_exportBackupAction->setEnabled(unlocked);
    if (m_importBackupAction) m_importBackupAction->setEnabled(true);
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
            tr("Moodboost could not verify database encryption on startup. "
               "Startup has been stopped to protect your privacy."));
        return false;
    }

    const QString dbName = (m_vaultService && !m_vaultService->databaseFilePath().isEmpty())
                               ? QFileInfo(m_vaultService->databaseFilePath()).fileName()
                               : QStringLiteral("moodboost.db");
    if (m_vaultService && m_vaultService->vaultExists()) {
        m_unlockWidget->prepareForShow();
        m_rootStack->setCurrentWidget(m_unlockWidget);
        setWindowTitle(tr("%1 [Locked] - Moodboost").arg(dbName));
        updateUnlockedMenuState(false);
        statusBar()->showMessage(tr("Vault locked"));
    } else {
        showWelcomeScreen();
    }
    return true;
}

void MainWindow::showWelcomeScreen()
{
    if (m_vaultService && m_vaultService->isUnlocked()) {
        executeLockSequence();
    }
    if (m_welcomeWidget) {
        m_welcomeWidget->refreshRecentVaults();
        m_rootStack->setCurrentWidget(m_welcomeWidget);
    }
    setWindowTitle(tr("Moodboost"));
    updateUnlockedMenuState(false);
    statusBar()->showMessage(tr("No vault open"));
}

void MainWindow::onCreateNewVault()
{
    if (!m_vaultService) {
        return;
    }
    const QString defaultFile = QDir(m_vaultService->dataDirectory()).filePath(QStringLiteral("moodboost.db"));
    const QString chosenPath = QFileDialog::getSaveFileName(
        this,
        tr("Create New Moodboost Vault"),
        defaultFile,
        tr("Moodboost Encrypted Vault (*.db)"));
    if (chosenPath.isEmpty()) {
        return;
    }

    if (m_vaultService->isUnlocked()) {
        executeLockSequence();
    }
    m_vaultService->setVaultFilePath(chosenPath);
    m_setupWidget->resetForm();
    m_rootStack->setCurrentWidget(m_setupWidget);
    setWindowTitle(tr("%1 [New] - Moodboost").arg(QFileInfo(chosenPath).fileName()));
    updateUnlockedMenuState(false);
    statusBar()->showMessage(tr("Creating new encrypted vault"));
}

void MainWindow::onOpenExistingVault()
{
    if (!m_vaultService) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Open Existing Moodboost Vault"),
        m_vaultService->dataDirectory(),
        tr("Moodboost Encrypted Vault (*.db);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    onOpenVaultAtPath(path);
}

void MainWindow::onOpenVaultAtPath(const QString& dbFilePath)
{
    if (!m_vaultService || dbFilePath.trimmed().isEmpty()) {
        return;
    }
    if (m_vaultService->isUnlocked()) {
        executeLockSequence();
    }
    m_vaultService->setVaultFilePath(dbFilePath);
    if (!m_vaultService->vaultExists()) {
        QMessageBox::warning(
            this,
            tr("Vault Metadata Missing"),
            tr("Could not find the companion .meta file beside:\n%1\n\n"
               "Ensure both the .db file and its companion vault.meta / <name>.meta file are in the same folder, "
               "or use 'Import Vault Backup (.mbbackup)' to restore from a single-file encrypted backup.")
                .arg(QDir::toNativeSeparators(dbFilePath)));
        showWelcomeScreen();
        return;
    }
    m_vaultService->recordRecentVault(dbFilePath);
    if (m_themeService) {
        m_themeService->applyUiPrefs(m_vaultService->readUiPrefs(), false);
    }
    m_unlockWidget->prepareForShow();
    m_rootStack->setCurrentWidget(m_unlockWidget);
    setWindowTitle(tr("%1 [Locked] - Moodboost").arg(QFileInfo(dbFilePath).fileName()));
    updateUnlockedMenuState(false);
    statusBar()->showMessage(tr("Vault locked"));
}

void MainWindow::onCloseVault()
{
    showWelcomeScreen();
}

void MainWindow::onExportVaultBackup()
{
    if (!m_vaultService || !m_vaultService->isUnlocked()) {
        QMessageBox::information(this, tr("Unlock Required"), tr("Unlock a vault first to export an encrypted backup."));
        return;
    }

    const QString destPath = QFileDialog::getSaveFileName(
        this,
        tr("Export Encrypted Vault Backup"),
        QStringLiteral("moodboost-backup.mbbackup"),
        tr("Moodboost Encrypted Backup (*.mbbackup)"));
    if (destPath.isEmpty()) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Backup Passphrase"));
    dlg.setMinimumWidth(420);
    auto* layout = new QVBoxLayout(&dlg);
    auto* lbl = new QLabel(tr("Enter a passphrase to encrypt this .mbbackup file (minimum 10 characters):"), &dlg);
    lbl->setWordWrap(true);
    layout->addWidget(lbl);
    auto* passInput = new PassphraseInputWidget(tr("Backup passphrase"), &dlg);
    layout->addWidget(passInput);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    layout->addWidget(buttons);
    connect(passInput, &PassphraseInputWidget::returnPressed, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    passInput->setFocusToInput();
    if (dlg.exec() != QDialog::Accepted || passInput->isEmpty()) {
        passInput->resetAndScrub();
        return;
    }
    SecureByteBuffer backupPass = passInput->extractPassphraseAndReset();

    auto* busy = new QProgressDialog(tr("Exporting encrypted vault backup…"), QString(), 0, 0, this);
    busy->setWindowModality(Qt::ApplicationModal);
    busy->setCancelButton(nullptr);
    busy->setMinimumDuration(0);
    busy->show();

    auto* watcher = new QFutureWatcher<VaultResult>(this);
    connect(watcher, &QFutureWatcher<VaultResult>::finished, this, [this, watcher, busy]() {
        const VaultResult r = watcher->result();
        watcher->deleteLater();
        busy->close();
        busy->deleteLater();
        if (r.ok()) {
            QMessageBox::information(this, tr("Backup Exported"), tr("Encrypted vault backup saved successfully."));
        } else {
            QMessageBox::warning(this, tr("Export Failed"), r.errorMessage);
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, destPath, backupPass = std::move(backupPass)]() mutable {
        VaultResult r = vs->exportBackup(destPath, backupPass);
        scrubMemory(backupPass.data(), backupPass.size());
        return r;
    }));
}

void MainWindow::onImportVaultBackup()
{
    if (!m_vaultService) {
        return;
    }

    const bool currentlyUnlocked = m_vaultService->isUnlocked();
    if (currentlyUnlocked) {
        const auto confirm = QMessageBox::warning(
            this,
            tr("Import Encrypted Backup"),
            tr("Importing a backup will verify its integrity and replace all data in the currently open vault. Continue?"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (confirm != QMessageBox::Yes) {
            return;
        }
    }

    const QString srcPath = QFileDialog::getOpenFileName(
        this,
        tr("Select Encrypted Vault Backup"),
        QString(),
        tr("Moodboost Encrypted Backup (*.mbbackup);;All Files (*)"));
    if (srcPath.isEmpty()) {
        return;
    }

    QString destDbPath;
    if (!currentlyUnlocked) {
        const QString defaultDest = QDir(m_vaultService->dataDirectory()).filePath(QStringLiteral("moodboost.db"));
        destDbPath = QFileDialog::getSaveFileName(
            this,
            tr("Choose Destination Vault File"),
            defaultDest,
            tr("Moodboost Encrypted Vault (*.db)"));
        if (destDbPath.isEmpty()) {
            return;
        }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Backup Passphrase"));
    dlg.setMinimumWidth(420);
    auto* layout = new QVBoxLayout(&dlg);
    auto* lbl = new QLabel(tr("Enter the passphrase that was used to encrypt this .mbbackup file:"), &dlg);
    lbl->setWordWrap(true);
    layout->addWidget(lbl);
    auto* passInput = new PassphraseInputWidget(tr("Backup passphrase"), &dlg);
    layout->addWidget(passInput);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    layout->addWidget(buttons);
    connect(passInput, &PassphraseInputWidget::returnPressed, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    passInput->setFocusToInput();
    if (dlg.exec() != QDialog::Accepted || passInput->isEmpty()) {
        passInput->resetAndScrub();
        return;
    }
    SecureByteBuffer backupPass = passInput->extractPassphraseAndReset();

    auto* busy = new QProgressDialog(tr("Verifying and importing encrypted vault backup…"), QString(), 0, 0, this);
    busy->setWindowModality(Qt::ApplicationModal);
    busy->setCancelButton(nullptr);
    busy->setMinimumDuration(0);
    busy->show();

    auto* watcher = new QFutureWatcher<VaultResult>(this);
    connect(watcher, &QFutureWatcher<VaultResult>::finished, this, [this, watcher, busy, currentlyUnlocked]() {
        const VaultResult r = watcher->result();
        watcher->deleteLater();
        busy->close();
        busy->deleteLater();
        if (r.ok()) {
            if (currentlyUnlocked) {
                if (m_homeWidget) m_homeWidget->refreshDashboard();
                if (m_profileWidget) m_profileWidget->loadSettingsIntoUi();
                updateCompanionNavVisibility();
                updateTorChatNavVisibility();
                QMessageBox::information(this, tr("Import Complete"), tr("Encrypted backup verified and imported."));
            } else {
                onVaultReady();
                QMessageBox::information(this, tr("Vault Restored"), tr("Encrypted backup verified, restored, and unlocked."));
            }
        } else {
            QMessageBox::warning(this, tr("Import Failed"), r.errorMessage);
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, srcPath, destDbPath, currentlyUnlocked,
                                          backupPass = std::move(backupPass)]() mutable {
        VaultResult r = currentlyUnlocked
                            ? vs->importBackup(srcPath, backupPass)
                            : vs->importBackupToVaultFile(srcPath, backupPass, destDbPath);
        scrubMemory(backupPass.data(), backupPass.size());
        return r;
    }));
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

    m_vaultService->recordRecentVault(m_vaultService->databaseFilePath());

    // Fast unlock: refresh active Home dashboard immediately; other tabs refresh lazily on selection
    m_homeWidget->refreshDashboard();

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
    setWindowTitle(tr("%1 - Moodboost").arg(dbName));
    statusBar()->showMessage(tr("Vault unlocked (Encrypted)"));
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

    // Order: AI Companion is cleanly ABOVE Profile & Settings (uniform KeePassXC-style monochrome SVGs)
    auto addNavEntry = [this](const QString& iconPath, const QString& label) {
        auto* item = new QListWidgetItem(label);
        ThemeService::setThemedIcon(item, iconPath);
        m_navSidebar->addItem(item);
    };
    addNavEntry(QStringLiteral(":/icons/home.svg"), tr("Home"));
    addNavEntry(QStringLiteral(":/icons/journal.svg"), tr("Mood Journal"));
    addNavEntry(QStringLiteral(":/icons/analytics.svg"), tr("Analytics"));
    addNavEntry(QStringLiteral(":/icons/library.svg"), tr("Wellness Library"));
    addNavEntry(QStringLiteral(":/icons/tasks.svg"), tr("To-Do & Focus"));
    addNavEntry(QStringLiteral(":/icons/games.svg"), tr("Mindfulness & Games"));
    addNavEntry(QStringLiteral(":/icons/companion.svg"), tr("AI Companion"));
    addNavEntry(QStringLiteral(":/icons/tor.svg"), tr("Anonymous Chat (Tor)"));
    addNavEntry(QStringLiteral(":/icons/profile.svg"), tr("Profile & Settings"));

    m_viewStack = new QStackedWidget(splitter);

    m_homeWidget = new HomeWidget(
        m_moodRepo.get(), m_settingsRepo.get(), m_achievementRepo.get(),
        m_affirmationService, m_streakService, m_archiveService, m_aiService, m_viewStack);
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
    connect(m_homeWidget, &HomeWidget::navigateToLibraryRequested, this, [this]() {
        m_navSidebar->setCurrentRow(kLibraryIndex);
    });
    connect(m_homeWidget, &HomeWidget::openArchiveItemRequested, this, [this](const CachedContentItem& item) {
        m_navSidebar->setCurrentRow(kLibraryIndex);
        m_libraryWidget->openArchiveItem(item);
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
            m_trayIcon->showMessage(tr("Moodboost Focus"), msg, QSystemTrayIcon::Information, 5000);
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
        setWindowTitle(tr("%1 [Locked] - Moodboost").arg(dbName));
    } else {
        m_setupWidget->resetForm();
        m_rootStack->setCurrentWidget(m_setupWidget);
        setWindowTitle(tr("New Vault - Moodboost"));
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
    QDialog dlg(this);
    dlg.setWindowTitle(tr("About Moodboost"));
    dlg.setMinimumSize(520, 420);

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(14);

    // Header: App Logo + Title & Version
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(14);
    auto* logoLbl = new QLabel(&dlg);
    logoLbl->setPixmap(QIcon(QStringLiteral(":/icons/app_logo.png")).pixmap(56, 56));
    logoLbl->setFixedSize(56, 56);
    headerRow->addWidget(logoLbl, 0, Qt::AlignVCenter);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    auto* nameLbl = new QLabel(tr("Moodboost"), &dlg);
    nameLbl->setProperty("role", QStringLiteral("dialogTitle"));
    titleCol->addWidget(nameLbl);

    auto* verLbl = new QLabel(tr("Version %1").arg(QStringLiteral(MOODBOOST_VERSION)), &dlg);
    verLbl->setProperty("role", QStringLiteral("muted"));
    titleCol->addWidget(verLbl);
    headerRow->addLayout(titleCol, 1);
    root->addLayout(headerRow);

    // 3-Tab KeePassXC-Style About Tabs: About | Contributors | Debug Info
    auto* tabs = new QTabWidget(&dlg);

    // Tab 1: About
    auto* aboutPage = new QWidget(tabs);
    auto* aboutLayout = new QVBoxLayout(aboutPage);
    aboutLayout->setContentsMargins(14, 14, 14, 14);
    aboutLayout->setSpacing(10);

    auto* aboutBrowser = new QTextBrowser(aboutPage);
    aboutBrowser->setOpenExternalLinks(true);
    aboutBrowser->setFrameShape(QFrame::NoFrame);
    aboutBrowser->setHtml(
        tr("<p><b>Moodboost</b> is a private, encrypted desktop wellness companion with a mood journal, "
           "Internet Archive wellness library, mindfulness tools, relaxing offline games, an optional "
           "on-device AI companion, and optional anonymous Tor community chat.</p>"
           "<p><b>Copyright:</b> Copyright (C) 2026 Arnab Das.</p>"
           "<p><b>License:</b> Distributed under the GNU General Public License v3.0 or later (GPL-3.0-or-later).</p>"
           "<p><b>Project Home:</b> <a href=\"https://github.com/thisisarnabdas/MoodBoost\">"
           "https://github.com/thisisarnabdas/MoodBoost</a></p>"));
    aboutLayout->addWidget(aboutBrowser, 1);
    tabs->addTab(aboutPage, tr("About"));

    // Tab 2: Contributors
    auto* contribPage = new QWidget(tabs);
    auto* contribLayout = new QVBoxLayout(contribPage);
    contribLayout->setContentsMargins(14, 14, 14, 14);
    contribLayout->setSpacing(10);

    auto* contribBrowser = new QTextBrowser(contribPage);
    contribBrowser->setOpenExternalLinks(true);
    contribBrowser->setFrameShape(QFrame::NoFrame);
    contribBrowser->setHtml(
        tr("<p><b>Creator &amp; Lead Developer</b><br>"
           "Arnab Das</p>"
           "<p><b>Open-Source Projects &amp; Libraries</b></p>"
           "<ul>"
           "<li><b>Qt 6</b> (LGPLv3 / GPLv3)</li>"
           "<li><b>SQLCipher &amp; SQLiteCpp</b> (BSD / MIT)</li>"
           "<li><b>Botan Cryptography Library</b> (BSD-2-Clause)</li>"
           "<li><b>llama.cpp / GGML</b> (MIT)</li>"
           "<li><b>Tor Expert Bundle</b> (BSD-3-Clause)</li>"
           "<li><b>Internet Archive</b> (archive.org open-license books, audio &amp; media)</li>"
           "</ul>"));
    contribLayout->addWidget(contribBrowser, 1);
    tabs->addTab(contribPage, tr("Contributors"));

    // Tab 3: Debug Info
    auto* debugPage = new QWidget(tabs);
    auto* debugLayout = new QVBoxLayout(debugPage);
    debugLayout->setContentsMargins(14, 14, 14, 14);
    debugLayout->setSpacing(10);

    QString cipherVer;
    Database::verifySqlCipherLinked(&cipherVer);
    const VaultUiPrefs uiPrefs = m_themeService ? m_themeService->currentPrefs() : VaultUiPrefs{};
    const QString debugText = QStringLiteral(
        "Moodboost %1\n"
        "Qt: %2 (Platform: %3)\n"
        "OS: %4 (%5)\n"
        "SQLCipher: %6\n"
        "Theme: %7 (Effective: %8)\n"
        "Text Scale: %9%\n"
        "Language: %10\n")
        .arg(QStringLiteral(MOODBOOST_VERSION),
             QString::fromLatin1(qVersion()),
             QGuiApplication::platformName(),
             QSysInfo::prettyProductName(),
             QSysInfo::currentCpuArchitecture(),
             cipherVer.isEmpty() ? QStringLiteral("Unavailable") : cipherVer,
             uiPrefs.theme,
             (m_themeService && m_themeService->isEffectiveDark()) ? QStringLiteral("dark") : QStringLiteral("light"),
             QString::number(uiPrefs.textScale),
             uiPrefs.language);

    auto* debugEdit = new QPlainTextEdit(debugPage);
    debugEdit->setReadOnly(true);
    debugEdit->setPlainText(debugText);
    debugLayout->addWidget(debugEdit, 1);

    auto* copyRow = new QHBoxLayout();
    copyRow->addStretch(1);
    auto* copyBtn = new QPushButton(tr("Copy to Clipboard"), debugPage);
    copyBtn->setCursor(Qt::PointingHandCursor);
    connect(copyBtn, &QPushButton::clicked, &dlg, [debugText, copyBtn]() {
        if (QClipboard* cb = QGuiApplication::clipboard()) {
            cb->setText(debugText);
            copyBtn->setText(QObject::tr("Copied!"));
        }
    });
    copyRow->addWidget(copyBtn);
    debugLayout->addLayout(copyRow);
    tabs->addTab(debugPage, tr("Debug Info"));

    root->addWidget(tabs, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::accept);
    root->addWidget(buttons);

    dlg.exec();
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

void MainWindow::executeShutdownSequence()
{
    m_isShuttingDown = true;

    // Hide window and tray icon immediately so exit feels instantaneous (0 ms visual latency)
    hide();
    if (m_trayIcon) {
        m_trayIcon->hide();
    }

    if (m_libraryWidget) {
        if (auto* player = m_libraryWidget->findChild<PlayerWidget*>()) {
            player->stopAndClear();
        }
    }
    if (m_aiService) {
        m_aiService->cancelAndClearMemory();
    }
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
    if (m_reminderService) {
        m_reminderService->stop();
    }
    if (m_idleLockService) {
        m_idleLockService->setArmed(false);
    }
    if (m_vaultService) {
        m_vaultService->lockVault();
    }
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

    executeShutdownSequence();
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
