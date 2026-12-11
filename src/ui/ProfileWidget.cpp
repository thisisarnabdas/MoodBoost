// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ProfileWidget.h"

#include "core/KeyDerivation.h"
#include "core/SecureBuffer.h"
#include "services/TorChatService.h"
#include "ui/PassphraseInputWidget.h"

#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProgressDialog>
#include <QScrollArea>
#include <QTime>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace moodboost {

namespace {

void populateHelplineCountries(QComboBox* combo)
{
    QFile f(QStringLiteral(":/content/helplines.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        const QJsonArray arr = doc.object().value(QStringLiteral("countries")).toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject obj = v.toObject();
            const QString code = obj.value(QStringLiteral("code")).toString();
            const QString name = obj.value(QStringLiteral("name")).toString();
            combo->addItem(QStringLiteral("%1 (%2)").arg(name, code), code);
        }
    }
    if (combo->count() == 0) {
        combo->addItem(QStringLiteral("United States (US)"), QStringLiteral("US"));
    }
}

bool promptSinglePassphrase(QWidget* parent,
                            const QString& title,
                            const QString& promptText,
                            SecureByteBuffer& outPassphrase)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(400);
    auto* layout = new QVBoxLayout(&dlg);
    auto* lbl = new QLabel(promptText, &dlg);
    lbl->setWordWrap(true);
    layout->addWidget(lbl);

    auto* passInput = new PassphraseInputWidget(QObject::tr("Enter passphrase"), &dlg);
    layout->addWidget(passInput);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    layout->addWidget(buttons);
    QObject::connect(passInput, &PassphraseInputWidget::returnPressed, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    passInput->setFocusToInput();
    if (dlg.exec() != QDialog::Accepted || passInput->isEmpty()) {
        passInput->resetAndScrub();
        return false;
    }
    outPassphrase = passInput->extractPassphraseAndReset();
    return true;
}

} // namespace

ProfileWidget::ProfileWidget(VaultService* vaultService,
                             SettingsRepository* settingsRepo,
                             AIChatRepository* aiChatRepo,
                             ThemeService* themeService,
                             ReminderService* reminderService,
                             IdleLockService* idleLockService,
                             ModelManager* modelManager,
                             AIService* aiService,
                             TorDaemonManager* torDaemonManager,
                             QWidget* parent)
    : QWidget(parent)
    , m_vaultService(vaultService)
    , m_settingsRepo(settingsRepo)
    , m_aiChatRepo(aiChatRepo)
    , m_themeService(themeService)
    , m_reminderService(reminderService)
    , m_idleLockService(idleLockService)
    , m_modelManager(modelManager)
    , m_aiService(aiService)
    , m_torDaemonManager(torDaemonManager)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scrollArea);

    auto* content = new QWidget(scrollArea);
    content->setObjectName(QStringLiteral("ScrollCanvas"));
    auto* root = new QVBoxLayout(content);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(18);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* headerLbl = new QLabel(tr("Profile & Settings"), content);
    headerLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(headerLbl);

    auto* headerSub = new QLabel(tr("Configure appearance, reminders, auto-lock, local AI weights, and encrypted backups."), content);
    headerSub->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(headerSub);
    root->addLayout(headerCol);

    auto makeFormLabel = [](const QString& text, QWidget* parentWidget) {
        auto* l = new QLabel(text, parentWidget);
        l->setProperty("role", QStringLiteral("sectionLabel"));
        l->setMinimumWidth(185);
        return l;
    };

    // 1. Profile & Appearance Card
    auto* appearanceCard = new QFrame(content);
    appearanceCard->setProperty("card", true);
    auto* appLayout = new QVBoxLayout(appearanceCard);
    appLayout->setContentsMargins(20, 18, 20, 18);
    appLayout->setSpacing(12);

    auto* appTitle = new QLabel(tr("Profile & Appearance"), appearanceCard);
    appTitle->setProperty("role", QStringLiteral("cardTitle"));
    appLayout->addWidget(appTitle);

    auto* appForm = new QFormLayout();
    appForm->setHorizontalSpacing(18);
    appForm->setVerticalSpacing(12);
    appForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_displayNameEdit = new QLineEdit(appearanceCard);
    m_displayNameEdit->setAccessibleName(tr("Display name"));
    appForm->addRow(makeFormLabel(tr("Display name:"), appearanceCard), m_displayNameEdit);

    m_themeCombo = new QComboBox(appearanceCard);
    m_themeCombo->addItem(tr("Automatic (System)"), QStringLiteral("system"));
    m_themeCombo->addItem(tr("Light"), QStringLiteral("light"));
    m_themeCombo->addItem(tr("Dark"), QStringLiteral("dark"));
    m_themeCombo->setAccessibleName(tr("Theme mode"));
    appForm->addRow(makeFormLabel(tr("Theme:"), appearanceCard), m_themeCombo);

    auto* scaleRow = new QHBoxLayout();
    scaleRow->setSpacing(12);
    m_textScaleSlider = new QSlider(Qt::Horizontal, appearanceCard);
    m_textScaleSlider->setRange(85, 150);
    m_textScaleSlider->setSingleStep(5);
    m_textScaleSlider->setValue(100);
    m_textScaleSlider->setAccessibleName(tr("Text scale percentage"));
    m_textScaleValueLbl = new QLabel(QStringLiteral("100%"), appearanceCard);
    m_textScaleValueLbl->setFixedWidth(48);
    scaleRow->addWidget(m_textScaleSlider, 1);
    scaleRow->addWidget(m_textScaleValueLbl);
    appForm->addRow(makeFormLabel(tr("Text size:"), appearanceCard), scaleRow);
    connect(m_textScaleSlider, &QSlider::valueChanged, this, [this](int val) {
        m_textScaleValueLbl->setText(QStringLiteral("%1%").arg(val));
    });

    m_languageCombo = new QComboBox(appearanceCard);
    m_languageCombo->addItem(tr("English"), QStringLiteral("en"));
    m_languageCombo->addItem(tr("Español"), QStringLiteral("es"));
    m_languageCombo->addItem(tr("বাংলা (Bengali)"), QStringLiteral("bn"));
    m_languageCombo->setAccessibleName(tr("Interface language"));
    appForm->addRow(makeFormLabel(tr("Language:"), appearanceCard), m_languageCombo);

    m_countryCombo = new QComboBox(appearanceCard);
    populateHelplineCountries(m_countryCombo);
    m_countryCombo->setAccessibleName(tr("Helpline country"));
    appForm->addRow(makeFormLabel(tr("Support helpline country:"), appearanceCard), m_countryCombo);
    appLayout->addLayout(appForm);

    auto* metaDiscLbl = new QLabel(
        tr("Note: Non-sensitive display preferences (theme, text size, and language) are stored unencrypted in vault.meta so the Unlock screen matches your display settings."),
        appearanceCard);
    metaDiscLbl->setProperty("role", QStringLiteral("muted"));
    metaDiscLbl->setWordWrap(true);
    appLayout->addWidget(metaDiscLbl);
    root->addWidget(appearanceCard);

    // 2. Reminders, Tray & Auto-Lock Card
    auto* behaviorCard = new QFrame(content);
    behaviorCard->setProperty("card", true);
    auto* behLayout = new QVBoxLayout(behaviorCard);
    behLayout->setContentsMargins(20, 18, 20, 18);
    behLayout->setSpacing(12);

    auto* behTitle = new QLabel(tr("Reminders & Auto-Lock"), behaviorCard);
    behTitle->setProperty("role", QStringLiteral("cardTitle"));
    behLayout->addWidget(behTitle);

    auto* behForm = new QFormLayout();
    behForm->setHorizontalSpacing(18);
    behForm->setVerticalSpacing(12);
    behForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    auto* remRow = new QHBoxLayout();
    remRow->setSpacing(12);
    m_reminderCheck = new QCheckBox(tr("Enable daily generic check-in reminder"), behaviorCard);
    m_reminderCheck->setAccessibleName(tr("Enable daily reminder"));
    m_reminderTimeEdit = new QTimeEdit(behaviorCard);
    m_reminderTimeEdit->setDisplayFormat(QStringLiteral("HH:mm"));
    m_reminderTimeEdit->setAccessibleName(tr("Daily reminder time"));
    remRow->addWidget(m_reminderCheck);
    remRow->addWidget(m_reminderTimeEdit);
    remRow->addStretch(1);
    behForm->addRow(makeFormLabel(tr("Daily reminder:"), behaviorCard), remRow);

    m_closeToTrayCheck = new QCheckBox(tr("Minimize to system tray when closing window"), behaviorCard);
    m_closeToTrayCheck->setAccessibleName(tr("Close to system tray"));
    behForm->addRow(makeFormLabel(tr("Window close:"), behaviorCard), m_closeToTrayCheck);

    m_autoLockSpin = new QSpinBox(behaviorCard);
    m_autoLockSpin->setRange(1, 60);
    m_autoLockSpin->setSuffix(tr(" minutes"));
    m_autoLockSpin->setMaximumWidth(160);
    m_autoLockSpin->setAccessibleName(tr("Auto-lock inactivity timeout in minutes"));
    behForm->addRow(makeFormLabel(tr("Auto-lock timeout:"), behaviorCard), m_autoLockSpin);

    m_lockOnMinimizeCheck = new QCheckBox(tr("Lock vault immediately when window is minimized"), behaviorCard);
    m_lockOnMinimizeCheck->setAccessibleName(tr("Lock vault on minimize"));
    behForm->addRow(makeFormLabel(tr("Minimize lock:"), behaviorCard), m_lockOnMinimizeCheck);
    behLayout->addLayout(behForm);
    root->addWidget(behaviorCard);

    // 3. Content & Games Card
    auto* contentCard = new QFrame(content);
    contentCard->setProperty("card", true);
    auto* contLayout = new QVBoxLayout(contentCard);
    contLayout->setContentsMargins(20, 18, 20, 18);
    contLayout->setSpacing(10);

    auto* contTitle = new QLabel(tr("Content & Activities"), contentCard);
    contTitle->setProperty("role", QStringLiteral("cardTitle"));
    contLayout->addWidget(contTitle);

    m_onlineContentCheck = new QCheckBox(tr("Enable online wellness media search (Internet Archive)"), contentCard);
    m_onlineContentCheck->setAccessibleName(tr("Enable online content"));
    contLayout->addWidget(m_onlineContentCheck);

    auto* onlineDisc = new QLabel(
        tr("Privacy notice: When enabled, searches and playback connect directly to archive.org, which will see your IP address and search terms."),
        contentCard);
    onlineDisc->setProperty("role", QStringLiteral("muted"));
    onlineDisc->setWordWrap(true);
    contLayout->addWidget(onlineDisc);

    m_gameMoodTuningCheck = new QCheckBox(tr("Enable mood-aware game recommendations & pacing"), contentCard);
    m_gameMoodTuningCheck->setAccessibleName(tr("Enable mood-aware game tuning"));
    contLayout->addWidget(m_gameMoodTuningCheck);
    root->addWidget(contentCard);

    // 4. Local AI Companion Card (§4.11, §4.12)
    auto* aiCard = new QFrame(content);
    aiCard->setProperty("card", true);
    auto* aiLayout = new QVBoxLayout(aiCard);
    aiLayout->setContentsMargins(20, 18, 20, 18);
    aiLayout->setSpacing(12);

    auto* aiTitle = new QLabel(tr("Local AI Companion (Optional, 100% Offline Inference)"), aiCard);
    aiTitle->setProperty("role", QStringLiteral("cardTitle"));
    aiLayout->addWidget(aiTitle);

    m_aiEnableCheck = new QCheckBox(tr("Enable local AI companion, reflections, and search suggestions"), aiCard);
    m_aiEnableCheck->setAccessibleName(tr("Enable local AI features"));
    aiLayout->addWidget(m_aiEnableCheck);

    auto* aiDisc = new QLabel(
        tr("Enabling a model downloads weights once from Hugging Face (no account required). All prompts and replies run 100% locally on your CPU; your journal data never leaves your device."),
        aiCard);
    aiDisc->setProperty("role", QStringLiteral("muted"));
    aiDisc->setWordWrap(true);
    aiLayout->addWidget(aiDisc);

    auto* aiForm = new QFormLayout();
    aiForm->setHorizontalSpacing(18);
    aiForm->setVerticalSpacing(12);
    aiForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_aiProfileCombo = new QComboBox(aiCard);
    m_aiProfileCombo->setAccessibleName(tr("Select AI model profile"));
    if (m_modelManager) {
        for (const auto& p : m_modelManager->availableProfiles()) {
            const double gb = static_cast<double>(p.sizeBytes) / (1024.0 * 1024.0 * 1024.0);
            const QString label = QStringLiteral("%1 (~%2 GB download, ~%3 MB RAM, %4)")
                                      .arg(p.name)
                                      .arg(gb, 0, 'f', 2)
                                      .arg(p.ramMbApprox)
                                      .arg(p.license);
            m_aiProfileCombo->addItem(label, p.id);
        }
    }
    aiForm->addRow(makeFormLabel(tr("Model profile:"), aiCard), m_aiProfileCombo);
    aiLayout->addLayout(aiForm);

    m_modelStatusLabel = new QLabel(aiCard);
    m_modelStatusLabel->setProperty("role", QStringLiteral("muted"));
    m_modelStatusLabel->setWordWrap(true);
    aiLayout->addWidget(m_modelStatusLabel);

    m_modelDownloadBar = new QProgressBar(aiCard);
    m_modelDownloadBar->setRange(0, 100);
    m_modelDownloadBar->hide();
    m_modelDownloadBar->setAccessibleName(tr("AI model download progress"));
    aiLayout->addWidget(m_modelDownloadBar);

    auto* modelBtnRow = new QHBoxLayout();
    modelBtnRow->setSpacing(10);
    m_downloadModelBtn = new QPushButton(tr("Download Model"), aiCard);
    m_downloadModelBtn->setProperty("primary", true);
    m_downloadModelBtn->setCursor(Qt::PointingHandCursor);
    m_downloadModelBtn->setAccessibleName(tr("Download selected AI model"));
    m_cancelDownloadBtn = new QPushButton(tr("Cancel Download"), aiCard);
    m_cancelDownloadBtn->setCursor(Qt::PointingHandCursor);
    m_cancelDownloadBtn->hide();
    m_cancelDownloadBtn->setAccessibleName(tr("Cancel AI model download"));
    m_deleteModelBtn = new QPushButton(tr("Delete Model"), aiCard);
    m_deleteModelBtn->setCursor(Qt::PointingHandCursor);
    m_deleteModelBtn->setAccessibleName(tr("Delete installed AI model"));
    auto* importGgufBtn = new QPushButton(tr("Use a local .gguf file…"), aiCard);
    importGgufBtn->setCursor(Qt::PointingHandCursor);
    importGgufBtn->setAccessibleName(tr("Import verified local GGUF model file"));

    modelBtnRow->addWidget(m_downloadModelBtn);
    modelBtnRow->addWidget(m_cancelDownloadBtn);
    modelBtnRow->addWidget(m_deleteModelBtn);
    modelBtnRow->addWidget(importGgufBtn);
    modelBtnRow->addStretch(1);
    aiLayout->addLayout(modelBtnRow);

    auto* histRow = new QHBoxLayout();
    histRow->setSpacing(12);
    m_aiSaveHistoryCheck = new QCheckBox(tr("Save Companion chat history in encrypted vault"), aiCard);
    m_aiSaveHistoryCheck->setAccessibleName(tr("Save AI chat history"));
    auto* clearChatBtn = new QPushButton(tr("Clear AI Chat History"), aiCard);
    clearChatBtn->setCursor(Qt::PointingHandCursor);
    clearChatBtn->setAccessibleName(tr("Clear all AI chat history"));
    histRow->addWidget(m_aiSaveHistoryCheck, 1);
    histRow->addWidget(clearChatBtn);
    aiLayout->addLayout(histRow);
    root->addWidget(aiCard);

    // 5. Optional Tor-Based Anonymous Fixed Group Chat Card
    auto* torCard = new QFrame(content);
    torCard->setProperty("card", true);
    auto* torLayout = new QVBoxLayout(torCard);
    torLayout->setContentsMargins(20, 18, 20, 18);
    torLayout->setSpacing(12);

    auto* torTitle = new QLabel(tr("Anonymous Group Chat over Tor (Optional)"), torCard);
    torTitle->setProperty("role", QStringLiteral("cardTitle"));
    torLayout->addWidget(torTitle);

    m_torChatEnableCheck = new QCheckBox(
        tr("Enable Tor-routed anonymous group chat (auto-joins %1)").arg(TorChatService::fixedChannel()),
        torCard);
    m_torChatEnableCheck->setAccessibleName(tr("Enable Tor anonymous group chat"));
    torLayout->addWidget(m_torChatEnableCheck);

    auto* torDisc = new QLabel(
        tr("Disabled by default. When enabled, MoodBoost routes all group chat traffic strictly through your local Tor SOCKS5 proxy to a Tor v3 .onion hidden service with zero clearnet fallback or local DNS leaks. Everyone automatically joins the fixed room %1 under a random anonymous alias, and messages stay in RAM only.")
            .arg(TorChatService::fixedChannel()),
        torCard);
    torDisc->setProperty("role", QStringLiteral("muted"));
    torDisc->setWordWrap(true);
    torLayout->addWidget(torDisc);

    auto* torForm = new QFormLayout();
    torForm->setHorizontalSpacing(18);
    torForm->setVerticalSpacing(10);
    torForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    auto* socksRow = new QHBoxLayout();
    socksRow->setSpacing(8);
    m_torSocksHostEdit = new QLineEdit(torCard);
    m_torSocksHostEdit->setPlaceholderText(QStringLiteral("127.0.0.1"));
    m_torSocksHostEdit->setMaximumWidth(180);
    m_torSocksHostEdit->setAccessibleName(tr("Tor SOCKS5 proxy host"));
    m_torSocksPortSpin = new QSpinBox(torCard);
    m_torSocksPortSpin->setRange(1, 65535);
    m_torSocksPortSpin->setValue(9050);
    m_torSocksPortSpin->setMaximumWidth(100);
    m_torSocksPortSpin->setToolTip(tr("9050 for Tor service, 9150 for Tor Browser (auto-checked if 9050 is closed)"));
    m_torSocksPortSpin->setAccessibleName(tr("Tor SOCKS5 proxy port"));
    m_testTorBtn = new QPushButton(tr("Test Tor Proxy"), torCard);
    m_testTorBtn->setCursor(Qt::PointingHandCursor);
    socksRow->addWidget(m_torSocksHostEdit);
    socksRow->addWidget(m_torSocksPortSpin);
    socksRow->addWidget(m_testTorBtn);
    socksRow->addStretch(1);
    torForm->addRow(makeFormLabel(tr("Tor SOCKS5 proxy:"), torCard), socksRow);

    auto* onionRow = new QHBoxLayout();
    onionRow->setSpacing(8);
    m_torOnionHostEdit = new QLineEdit(torCard);
    m_torOnionHostEdit->setPlaceholderText(QStringLiteral(MOODBOOST_TOR_CHAT_HOST));
    m_torOnionHostEdit->setAccessibleName(tr("Tor .onion relay hostname"));
    m_torOnionPortSpin = new QSpinBox(torCard);
    m_torOnionPortSpin->setRange(1, 65535);
    m_torOnionPortSpin->setValue(MOODBOOST_TOR_CHAT_PORT);
    m_torOnionPortSpin->setMaximumWidth(100);
    m_torOnionPortSpin->setAccessibleName(tr("Tor .onion relay port"));
    m_torUseTlsCheck = new QCheckBox(tr("TLS"), torCard);
    m_torUseTlsCheck->setToolTip(tr("Enable TLS over Tor (only needed for TLS-enabled onion ports such as 6697)"));
    auto* resetTorBtn = new QPushButton(tr("Reset Defaults"), torCard);
    resetTorBtn->setCursor(Qt::PointingHandCursor);
    onionRow->addWidget(m_torOnionHostEdit, 1);
    onionRow->addWidget(m_torOnionPortSpin);
    onionRow->addWidget(m_torUseTlsCheck);
    onionRow->addWidget(resetTorBtn);
    torForm->addRow(makeFormLabel(tr("Onion relay (.onion):"), torCard), onionRow);
    torLayout->addLayout(torForm);

    m_torProbeStatusLabel = new QLabel(
        tr("New to Tor? Click '1-Click Setup & Start Tor' below to download, SHA-256 verify, and launch official Tor automatically."),
        torCard);
    m_torProbeStatusLabel->setProperty("role", QStringLiteral("muted"));
    m_torProbeStatusLabel->setWordWrap(true);
    torLayout->addWidget(m_torProbeStatusLabel);

    m_torSetupProgressBar = new QProgressBar(torCard);
    m_torSetupProgressBar->setRange(0, 100);
    m_torSetupProgressBar->setValue(0);
    m_torSetupProgressBar->hide();
    m_torSetupProgressBar->setAccessibleName(tr("Tor setup and bootstrap progress"));
    torLayout->addWidget(m_torSetupProgressBar);

    auto* torActionRow = new QHBoxLayout();
    torActionRow->setSpacing(10);
    m_oneClickTorBtn = new QPushButton(tr("1-Click Setup & Start Tor"), torCard);
    m_oneClickTorBtn->setProperty("primary", true);
    m_oneClickTorBtn->setCursor(Qt::PointingHandCursor);
    m_oneClickTorBtn->setAccessibleName(tr("One-click install and start official Tor"));

    m_updateTorBtn = new QPushButton(tr("Update Tor"), torCard);
    m_updateTorBtn->setCursor(Qt::PointingHandCursor);
    m_updateTorBtn->setEnabled(false);
    m_updateTorBtn->setAccessibleName(tr("Check and update built-in Tor to the latest official release"));

    m_cancelTorBtn = new QPushButton(tr("Cancel Setup"), torCard);
    m_cancelTorBtn->setCursor(Qt::PointingHandCursor);
    m_cancelTorBtn->hide();

    m_stopTorBtn = new QPushButton(tr("Stop Tor"), torCard);
    m_stopTorBtn->setCursor(Qt::PointingHandCursor);
    m_stopTorBtn->setEnabled(false);

    m_removeTorBtn = new QPushButton(tr("Remove Built-in Tor"), torCard);
    m_removeTorBtn->setCursor(Qt::PointingHandCursor);
    m_removeTorBtn->setEnabled(false);

    torActionRow->addWidget(m_oneClickTorBtn);
    torActionRow->addWidget(m_updateTorBtn);
    torActionRow->addWidget(m_cancelTorBtn);
    torActionRow->addWidget(m_stopTorBtn);
    torActionRow->addWidget(m_removeTorBtn);
    torActionRow->addStretch(1);
    torLayout->addLayout(torActionRow);
    root->addWidget(torCard);

    connect(m_testTorBtn, &QPushButton::clicked, this, &ProfileWidget::onTestTorProxyClicked);
    connect(m_oneClickTorBtn, &QPushButton::clicked, this, &ProfileWidget::onOneClickTorSetupClicked);
    connect(m_updateTorBtn, &QPushButton::clicked, this, [this]() {
        if (!m_torDaemonManager) {
            return;
        }
        const QString host = m_torSocksHostEdit->text().trimmed().isEmpty()
                                 ? QStringLiteral("127.0.0.1")
                                 : m_torSocksHostEdit->text().trimmed();
        const quint16 port = static_cast<quint16>(m_torSocksPortSpin->value());
        m_torDaemonManager->updateToLatestOneClick(host, port);
        refreshTorDaemonStatusUi();
    });
    connect(m_cancelTorBtn, &QPushButton::clicked, this, [this]() {
        if (m_torDaemonManager) {
            m_torDaemonManager->cancelSetup();
        }
    });
    connect(m_stopTorBtn, &QPushButton::clicked, this, &ProfileWidget::onStopTorClicked);
    connect(m_removeTorBtn, &QPushButton::clicked, this, &ProfileWidget::onRemoveTorClicked);
    connect(resetTorBtn, &QPushButton::clicked, this, [this]() {
        m_torSocksHostEdit->setText(QStringLiteral("127.0.0.1"));
        m_torSocksPortSpin->setValue(9050);
        m_torOnionHostEdit->setText(QStringLiteral(MOODBOOST_TOR_CHAT_HOST));
        m_torOnionPortSpin->setValue(MOODBOOST_TOR_CHAT_PORT);
        m_torUseTlsCheck->setChecked(false);
    });

    if (m_torDaemonManager) {
        connect(m_torDaemonManager, &TorDaemonManager::stateChanged, this,
                [this](TorDaemonManager::State, const QString&) {
                    refreshTorDaemonStatusUi();
                });
        connect(m_torDaemonManager, &TorDaemonManager::progressChanged, this,
                [this](int pct, const QString& detail) {
                    m_torSetupProgressBar->show();
                    m_torSetupProgressBar->setRange(0, 100);
                    m_torSetupProgressBar->setValue(pct);
                    m_torProbeStatusLabel->setText(detail);
                });
        connect(m_torDaemonManager, &TorDaemonManager::torReady, this,
                [this](const QString& host, quint16 activePort) {
                    m_torSocksHostEdit->setText(host);
                    m_torSocksPortSpin->setValue(activePort);
                    m_torChatEnableCheck->setChecked(true);
                    if (m_settingsRepo) {
                        m_settingsRepo->setTorSocksHost(host);
                        m_settingsRepo->setTorSocksPort(activePort);
                        m_settingsRepo->setTorChatEnabled(true);
                    }
                    emit torChatEnabledChanged(true);
                    refreshTorDaemonStatusUi();
                });
        connect(m_torDaemonManager, &TorDaemonManager::setupFailed, this,
                [this](const QString& err) {
                    refreshTorDaemonStatusUi();
                    m_torProbeStatusLabel->setText(err);
                });
    }

    // Save Settings button
    auto* saveBar = new QHBoxLayout();
    saveBar->addStretch(1);
    auto* saveBtn = new QPushButton(tr("Save All Settings"), content);
    saveBtn->setProperty("primary", true);
    saveBtn->setCursor(Qt::PointingHandCursor);
    saveBtn->setAccessibleName(tr("Save all settings"));
    saveBar->addWidget(saveBtn);
    root->addLayout(saveBar);

    // 5. Security, Backups & About Card
    auto* secCard = new QFrame(content);
    secCard->setProperty("card", true);
    auto* secLayout = new QVBoxLayout(secCard);
    secLayout->setContentsMargins(20, 18, 20, 18);
    secLayout->setSpacing(12);

    auto* secTitle = new QLabel(tr("Vault Security, Backups & About"), secCard);
    secTitle->setProperty("role", QStringLiteral("cardTitle"));
    secLayout->addWidget(secTitle);

    auto* secBtnRow1 = new QHBoxLayout();
    secBtnRow1->setSpacing(10);
    auto* changePassBtn = new QPushButton(tr("Change Master Passphrase…"), secCard);
    changePassBtn->setCursor(Qt::PointingHandCursor);
    changePassBtn->setAccessibleName(tr("Change master passphrase"));
    auto* exportBtn = new QPushButton(tr("Export Encrypted Backup (.mbbackup)…"), secCard);
    exportBtn->setCursor(Qt::PointingHandCursor);
    exportBtn->setAccessibleName(tr("Export encrypted vault backup"));
    auto* importBtn = new QPushButton(tr("Import Encrypted Backup (.mbbackup)…"), secCard);
    importBtn->setCursor(Qt::PointingHandCursor);
    importBtn->setAccessibleName(tr("Import encrypted vault backup"));
    secBtnRow1->addWidget(changePassBtn);
    secBtnRow1->addWidget(exportBtn);
    secBtnRow1->addWidget(importBtn);
    secBtnRow1->addStretch(1);
    secLayout->addLayout(secBtnRow1);

    auto* secBtnRow2 = new QHBoxLayout();
    secBtnRow2->setSpacing(10);
    auto* wipeBtn = new QPushButton(tr("Secure Wipe All Data…"), secCard);
    wipeBtn->setProperty("danger", true);
    wipeBtn->setCursor(Qt::PointingHandCursor);
    wipeBtn->setAccessibleName(tr("Securely wipe all vault data"));
    auto* aboutBtn = new QPushButton(tr("About & Open-Source Licenses…"), secCard);
    aboutBtn->setCursor(Qt::PointingHandCursor);
    aboutBtn->setAccessibleName(tr("About MoodBoost and licenses"));
    secBtnRow2->addWidget(wipeBtn);
    secBtnRow2->addStretch(1);
    secBtnRow2->addWidget(aboutBtn);
    secLayout->addLayout(secBtnRow2);
    root->addWidget(secCard);
    root->addStretch(1);

    scrollArea->setWidget(content);

    // Connections
    connect(saveBtn, &QPushButton::clicked, this, &ProfileWidget::onSaveGeneralSettings);
    connect(m_downloadModelBtn, &QPushButton::clicked, this, &ProfileWidget::onDownloadModelClicked);
    connect(m_cancelDownloadBtn, &QPushButton::clicked, this, [this]() {
        if (m_modelManager) {
            m_modelManager->cancelDownload();
        }
    });
    connect(m_deleteModelBtn, &QPushButton::clicked, this, &ProfileWidget::onDeleteModelClicked);
    connect(importGgufBtn, &QPushButton::clicked, this, &ProfileWidget::onImportLocalGgufClicked);
    connect(changePassBtn, &QPushButton::clicked, this, &ProfileWidget::onChangePassphraseClicked);
    connect(exportBtn, &QPushButton::clicked, this, &ProfileWidget::onExportBackupClicked);
    connect(importBtn, &QPushButton::clicked, this, &ProfileWidget::onImportBackupClicked);
    connect(wipeBtn, &QPushButton::clicked, this, &ProfileWidget::onSecureWipeClicked);
    connect(aboutBtn, &QPushButton::clicked, this, &ProfileWidget::onShowAboutClicked);

    connect(clearChatBtn, &QPushButton::clicked, this, [this]() {
        if (!m_aiChatRepo) {
            return;
        }
        const auto res = QMessageBox::question(
            this,
            tr("Clear AI Chat History"),
            tr("Delete all saved Companion conversations from your encrypted vault?"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (res == QMessageBox::Yes) {
            m_aiChatRepo->clearAllHistory();
            QMessageBox::information(this, tr("Cleared"), tr("AI chat history cleared."));
        }
    });

    connect(m_aiProfileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { refreshModelStatusUi(); });

    if (m_modelManager) {
        connect(m_modelManager, &ModelManager::downloadProgress, this,
                [this](const QString&, qint64 received, qint64 total) {
                    m_modelDownloadBar->show();
                    if (total > 0) {
                        m_modelDownloadBar->setRange(0, 100);
                        m_modelDownloadBar->setValue(static_cast<int>((received * 100) / total));
                    } else {
                        m_modelDownloadBar->setRange(0, 0);
                    }
                    m_cancelDownloadBtn->show();
                    m_downloadModelBtn->setEnabled(false);
                });

        connect(m_modelManager, &ModelManager::downloadSucceeded, this, [this](const QString& profileId, const QString&) {
            m_modelDownloadBar->hide();
            m_cancelDownloadBtn->hide();
            // Automatically activate and persist the newly downloaded profile & enable AI so chat works immediately
            const int idx = m_aiProfileCombo->findData(profileId);
            if (idx >= 0) {
                m_aiProfileCombo->setCurrentIndex(idx);
            }
            m_aiEnableCheck->setChecked(true);
            if (m_settingsRepo) {
                m_settingsRepo->setAiModelProfile(profileId);
                m_settingsRepo->setAiEnabled(true);
            }
            if (m_aiService) {
                m_aiService->setActiveProfileId(profileId);
                m_aiService->setEnabled(true);
            }
            emit aiEnabledChanged(true);
            refreshModelStatusUi();
            QMessageBox::information(this, tr("Model Ready"), tr("AI model downloaded, SHA-256 verified, and activated for Companion chat."));
        });

        connect(m_modelManager, &ModelManager::downloadFailed, this,
                [this](const QString&, const QString& err) {
                    m_modelDownloadBar->hide();
                    m_cancelDownloadBtn->hide();
                    refreshModelStatusUi();
                    QMessageBox::warning(this, tr("Download Failed"), err);
                });

        connect(m_modelManager, &ModelManager::downloadCancelled, this, [this](const QString&) {
            m_modelDownloadBar->hide();
            m_cancelDownloadBtn->hide();
            refreshModelStatusUi();
        });

        connect(m_modelManager, &ModelManager::modelDeleted, this, [this](const QString&) {
            refreshModelStatusUi();
        });
    }
}

void ProfileWidget::loadSettingsIntoUi()
{
    if (m_settingsRepo) {
        m_displayNameEdit->setText(m_settingsRepo->displayName());

        const int countryIdx = m_countryCombo->findData(m_settingsRepo->helplineCountry());
        if (countryIdx >= 0) {
            m_countryCombo->setCurrentIndex(countryIdx);
        }

        m_reminderCheck->setChecked(m_settingsRepo->dailyReminderEnabled());
        const QTime t = QTime::fromString(m_settingsRepo->reminderTime(), QStringLiteral("HH:mm"));
        m_reminderTimeEdit->setTime(t.isValid() ? t : QTime(20, 0));
        m_closeToTrayCheck->setChecked(m_settingsRepo->closeToTray());
        m_autoLockSpin->setValue(m_settingsRepo->autoLockMinutes());
        m_lockOnMinimizeCheck->setChecked(m_settingsRepo->lockOnMinimize());
        m_onlineContentCheck->setChecked(m_settingsRepo->onlineContentEnabled());
        m_gameMoodTuningCheck->setChecked(m_settingsRepo->gameMoodTuningEnabled());
        m_aiEnableCheck->setChecked(m_settingsRepo->aiEnabled());
        m_aiSaveHistoryCheck->setChecked(m_settingsRepo->aiSaveHistory());

        const int profIdx = m_aiProfileCombo->findData(m_settingsRepo->aiModelProfile());
        if (profIdx >= 0) {
            m_aiProfileCombo->setCurrentIndex(profIdx);
        }

        m_torChatEnableCheck->setChecked(m_settingsRepo->torChatEnabled());
        m_torSocksHostEdit->setText(m_settingsRepo->torSocksHost());
        m_torSocksPortSpin->setValue(m_settingsRepo->torSocksPort());
        m_torOnionHostEdit->setText(m_settingsRepo->torOnionHost());
        m_torOnionPortSpin->setValue(m_settingsRepo->torOnionPort());
        m_torUseTlsCheck->setChecked(m_settingsRepo->torOnionUseTls());
    }

    if (m_vaultService) {
        const VaultUiPrefs prefs = m_vaultService->readUiPrefs();
        const int themeIdx = m_themeCombo->findData(prefs.theme);
        if (themeIdx >= 0) {
            m_themeCombo->setCurrentIndex(themeIdx);
        }
        m_textScaleSlider->setValue(qBound(85, prefs.textScale, 150));
        m_textScaleValueLbl->setText(QStringLiteral("%1%").arg(m_textScaleSlider->value()));
        const int langIdx = m_languageCombo->findData(prefs.language);
        if (langIdx >= 0) {
            m_languageCombo->setCurrentIndex(langIdx);
        }
    }

    refreshModelStatusUi();
    refreshTorDaemonStatusUi();
}

void ProfileWidget::refreshTorDaemonStatusUi()
{
    if (!m_torDaemonManager) {
        return;
    }
    const auto st = m_torDaemonManager->state();
    const bool busy = m_torDaemonManager->isBusy();
    const bool running = (st == TorDaemonManager::State::Running);
    const bool installed = m_torDaemonManager->isTorInstalled();

    m_oneClickTorBtn->setEnabled(!busy && !running);
    m_oneClickTorBtn->setText(installed ? tr("1-Click Start Built-in Tor") : tr("1-Click Setup & Start Tor"));
    m_updateTorBtn->setEnabled(installed && !busy);
    m_cancelTorBtn->setVisible(busy);
    m_stopTorBtn->setEnabled(running);
    m_removeTorBtn->setEnabled(installed && !busy);

    if (busy) {
        m_torSetupProgressBar->show();
        if (st == TorDaemonManager::State::ResolvingRelease
            || st == TorDaemonManager::State::Verifying
            || st == TorDaemonManager::State::Extracting) {
            m_torSetupProgressBar->setRange(0, 0);
        } else {
            m_torSetupProgressBar->setRange(0, 100);
            m_torSetupProgressBar->setValue(m_torDaemonManager->progressPercent());
        }
    } else {
        m_torSetupProgressBar->hide();
    }

    if (!m_torDaemonManager->statusMessage().isEmpty()) {
        m_torProbeStatusLabel->setText(m_torDaemonManager->statusMessage());
    }
}

void ProfileWidget::refreshModelStatusUi()
{
    if (!m_modelManager) {
        return;
    }
    const QString profileId = m_aiProfileCombo->currentData().toString();
    const bool installed = m_modelManager->isModelInstalled(profileId);
    const bool downloading = m_modelManager->isDownloading();

    m_downloadModelBtn->setEnabled(!installed && !downloading);
    m_deleteModelBtn->setEnabled(installed && !downloading);
    m_cancelDownloadBtn->setVisible(downloading);

    if (downloading) {
        m_modelStatusLabel->setText(tr("Status: Downloading model…"));
    } else if (installed) {
        m_modelStatusLabel->setText(tr("Status: Installed & verified locally (%1).").arg(m_modelManager->modelFilePath(profileId)));
    } else {
        m_modelStatusLabel->setText(tr("Status: Not downloaded."));
    }
}

void ProfileWidget::onSaveGeneralSettings()
{
    const QString onionHost = m_torOnionHostEdit->text().trimmed().toLower();
    if (m_torChatEnableCheck->isChecked() && !TorChatService::isValidOnionHost(onionHost)) {
        QMessageBox::warning(
            this,
            tr("Invalid .onion Relay"),
            tr("Tor Anonymous Chat only allows Tor v3 .onion hidden service addresses (56-character base32 + .onion). "
               "Click 'Reset Defaults' to restore the default anonymous .onion relay."));
        return;
    }

    if (m_settingsRepo) {
        m_settingsRepo->setDisplayName(m_displayNameEdit->text().trimmed());
        m_settingsRepo->setHelplineCountry(m_countryCombo->currentData().toString());
        m_settingsRepo->setDailyReminderEnabled(m_reminderCheck->isChecked());
        m_settingsRepo->setReminderTime(m_reminderTimeEdit->time().toString(QStringLiteral("HH:mm")));
        m_settingsRepo->setCloseToTray(m_closeToTrayCheck->isChecked());
        m_settingsRepo->setAutoLockMinutes(m_autoLockSpin->value());
        m_settingsRepo->setLockOnMinimize(m_lockOnMinimizeCheck->isChecked());
        m_settingsRepo->setOnlineContentEnabled(m_onlineContentCheck->isChecked());
        m_settingsRepo->setGameMoodTuningEnabled(m_gameMoodTuningCheck->isChecked());
        m_settingsRepo->setAiEnabled(m_aiEnableCheck->isChecked());
        m_settingsRepo->setAiModelProfile(m_aiProfileCombo->currentData().toString());
        m_settingsRepo->setAiSaveHistory(m_aiSaveHistoryCheck->isChecked());
        m_settingsRepo->setTorChatEnabled(m_torChatEnableCheck->isChecked());
        m_settingsRepo->setTorSocksHost(m_torSocksHostEdit->text().trimmed());
        m_settingsRepo->setTorSocksPort(m_torSocksPortSpin->value());
        if (TorChatService::isValidOnionHost(onionHost)) {
            m_settingsRepo->setTorOnionHost(onionHost);
        }
        m_settingsRepo->setTorOnionPort(m_torOnionPortSpin->value());
        m_settingsRepo->setTorOnionUseTls(m_torUseTlsCheck->isChecked());
    }

    VaultUiPrefs prefs;
    prefs.theme = m_themeCombo->currentData().toString();
    prefs.textScale = m_textScaleSlider->value();
    prefs.language = m_languageCombo->currentData().toString();

    if (m_vaultService) {
        m_vaultService->updateUiPrefs(prefs);
    }
    if (m_themeService) {
        m_themeService->applyUiPrefs(prefs, true);
    }
    if (m_idleLockService) {
        m_idleLockService->setTimeoutMinutes(m_autoLockSpin->value());
        m_idleLockService->setLockOnMinimize(m_lockOnMinimizeCheck->isChecked());
    }
    if (m_reminderService) {
        m_reminderService->checkNow();
    }
    if (m_aiService) {
        m_aiService->setEnabled(m_aiEnableCheck->isChecked());
        m_aiService->setActiveProfileId(m_aiProfileCombo->currentData().toString());
    }

    emit aiEnabledChanged(m_aiEnableCheck->isChecked());
    emit torChatEnabledChanged(m_torChatEnableCheck->isChecked());
    refreshModelStatusUi();
    QMessageBox::information(this, tr("Settings Saved"), tr("Your settings have been saved."));
}

void ProfileWidget::onTestTorProxyClicked()
{
    const QString host = m_torSocksHostEdit->text().trimmed().isEmpty()
                             ? QStringLiteral("127.0.0.1")
                             : m_torSocksHostEdit->text().trimmed();
    const quint16 port = static_cast<quint16>(m_torSocksPortSpin->value());

    m_testTorBtn->setEnabled(false);
    m_torProbeStatusLabel->setText(tr("Testing Tor SOCKS5 proxy at %1:%2…").arg(host).arg(port));

    auto* watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this, [this, watcher]() {
        const auto res = watcher->result();
        watcher->deleteLater();
        m_testTorBtn->setEnabled(true);
        m_torProbeStatusLabel->setText(res.second);
    });

    watcher->setFuture(QtConcurrent::run([host, port]() -> QPair<bool, QString> {
        QString detail;
        if (TorChatService::probeTorSocksProxy(host, port, 1800, &detail)) {
            return {true, detail};
        }
        if ((host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost"))
            && (port == 9050 || port == 9150)) {
            const quint16 alt = (port == 9050) ? 9150 : 9050;
            QString altDetail;
            if (TorChatService::probeTorSocksProxy(host, alt, 1800, &altDetail)) {
                return {true, QObject::tr("%1 (detected automatically on alternate Tor port %2).").arg(altDetail).arg(alt)};
            }
        }
        return {false, detail};
    }));
}

void ProfileWidget::onOneClickTorSetupClicked()
{
    if (!m_torDaemonManager) {
        return;
    }
    const QString host = m_torSocksHostEdit->text().trimmed().isEmpty()
                             ? QStringLiteral("127.0.0.1")
                             : m_torSocksHostEdit->text().trimmed();
    const quint16 port = static_cast<quint16>(m_torSocksPortSpin->value());

    if (!m_torDaemonManager->isTorInstalled()) {
        const auto confirm = QMessageBox::question(
            this,
            tr("1-Click Tor Setup"),
            tr("Download and start the latest official Tor Expert Bundle from torproject.org (~23 MB)?\n\n"
               "• Automatically resolves the latest stable release from %1\n"
               "• Verifies SHA-256 against Tor Project's official sha256sums-signed-build.txt\n"
               "• Runs strictly client-only on local loopback SOCKS5\n"
               "• Automatically enables Anonymous Chat (Tor) when ready")
                .arg(TorDaemonManager::latestReleaseMetadataUrl().host()),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::Yes);
        if (confirm != QMessageBox::Yes) {
            return;
        }
    }

    m_torDaemonManager->setupAndStartOneClick(host, port);
    refreshTorDaemonStatusUi();
}

void ProfileWidget::onStopTorClicked()
{
    if (m_torDaemonManager) {
        m_torDaemonManager->stopDaemon();
        refreshTorDaemonStatusUi();
    }
}

void ProfileWidget::onRemoveTorClicked()
{
    if (!m_torDaemonManager) {
        return;
    }
    const auto confirm = QMessageBox::question(
        this,
        tr("Remove Built-in Tor"),
        tr("Stop and delete MoodBoost's downloaded Tor files from disk?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirm != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (!m_torDaemonManager->removeInstalledTor(&err)) {
        QMessageBox::warning(this, tr("Remove Failed"), err);
    }
    refreshTorDaemonStatusUi();
}

void ProfileWidget::onDownloadModelClicked()
{
    if (!m_modelManager) {
        return;
    }
    const QString profileId = m_aiProfileCombo->currentData().toString();
    const auto prof = m_modelManager->profileById(profileId);
    if (!prof.has_value()) {
        return;
    }

    const double gb = static_cast<double>(prof->sizeBytes) / (1024.0 * 1024.0 * 1024.0);
    const auto res = QMessageBox::question(
        this,
        tr("Download Local AI Model"),
        tr("Download %1 (~%2 GB) from Hugging Face?\n\n"
           "• License: %3\n"
           "• Approx. RAM usage: %4 MB\n"
           "• Download URL: %5\n"
           "• Verified automatically with SHA-256 after download.")
            .arg(prof->name)
            .arg(gb, 0, 'f', 2)
            .arg(prof->license)
            .arg(prof->ramMbApprox)
            .arg(prof->url.toString()),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::Yes);
    if (res != QMessageBox::Yes) {
        return;
    }

    if (!m_modelManager->startDownload(profileId)) {
        QMessageBox::warning(this, tr("Cannot Start Download"), tr("Could not start download (check available disk space)."));
    } else {
        refreshModelStatusUi();
    }
}

void ProfileWidget::onDeleteModelClicked()
{
    if (!m_modelManager) {
        return;
    }
    const QString profileId = m_aiProfileCombo->currentData().toString();
    const auto res = QMessageBox::question(
        this,
        tr("Delete Local AI Model"),
        tr("Delete the downloaded model file from disk?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (res != QMessageBox::Yes) {
        return;
    }

    if (m_aiService) {
        m_aiService->cancelAndClearMemory();
    }
    QString err;
    if (!m_modelManager->deleteModel(profileId, &err)) {
        QMessageBox::warning(this, tr("Delete Failed"), err);
    }
    refreshModelStatusUi();
}

void ProfileWidget::onImportLocalGgufClicked()
{
    if (!m_modelManager) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Select Verified .gguf Model File"),
        QString(),
        tr("GGUF Models (*.gguf);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    QString matchedId;
    QString err;
    if (m_modelManager->importVerifiedLocalGguf(path, &matchedId, &err)) {
        const int idx = m_aiProfileCombo->findData(matchedId);
        if (idx >= 0) {
            m_aiProfileCombo->setCurrentIndex(idx);
        }
        refreshModelStatusUi();
        QMessageBox::information(this, tr("Model Imported"), tr("Verified and imported model profile: %1").arg(matchedId));
    } else {
        QMessageBox::warning(this, tr("Import Rejected"), err.isEmpty() ? tr("SHA-256 did not match any manifest profile.") : err);
    }
}

void ProfileWidget::onChangePassphraseClicked()
{
    if (!m_vaultService) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Change Master Passphrase"));
    dlg.setMinimumWidth(440);
    auto* dl = new QVBoxLayout(&dlg);
    dl->setSpacing(10);

    dl->addWidget(new QLabel(tr("Current master passphrase:"), &dlg));
    auto* curInput = new PassphraseInputWidget(tr("Current passphrase"), &dlg);
    dl->addWidget(curInput);

    dl->addWidget(new QLabel(tr("New master passphrase (min 10 characters):"), &dlg));
    auto* newInput = new PassphraseInputWidget(tr("New passphrase"), &dlg);
    dl->addWidget(newInput);

    auto* strengthBar = new QProgressBar(&dlg);
    strengthBar->setRange(0, 100);
    strengthBar->setTextVisible(false);
    dl->addWidget(strengthBar);
    auto* strengthLbl = new QLabel(&dlg);
    dl->addWidget(strengthLbl);

    dl->addWidget(new QLabel(tr("Confirm new master passphrase:"), &dlg));
    auto* confirmInput = new PassphraseInputWidget(tr("Confirm new passphrase"), &dlg);
    dl->addWidget(confirmInput);

    connect(newInput, &PassphraseInputWidget::textChanged, &dlg, [newInput, strengthBar, strengthLbl]() {
        QString fb;
        strengthBar->setValue(KeyDerivation::evaluatePassphraseStrength(newInput->currentText(), &fb));
        strengthLbl->setText(fb);
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    dl->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&, curInput, newInput, confirmInput]() {
        if (curInput->isEmpty()) {
            QMessageBox::warning(&dlg, tr("Missing Passphrase"), tr("Enter your current passphrase."));
            return;
        }
        if (newInput->currentText().size() < 10) {
            QMessageBox::warning(&dlg, tr("Weak Passphrase"), tr("New passphrase must be at least 10 characters."));
            return;
        }
        if (newInput->currentText() != confirmInput->currentText()) {
            QMessageBox::warning(&dlg, tr("Mismatch"), tr("New passphrases do not match."));
            return;
        }
        dlg.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) {
        curInput->resetAndScrub();
        newInput->resetAndScrub();
        confirmInput->resetAndScrub();
        return;
    }

    SecureByteBuffer curPass = curInput->extractPassphraseAndReset();
    SecureByteBuffer newPass = newInput->extractPassphraseAndReset();
    confirmInput->resetAndScrub();

    auto* busy = new QProgressDialog(tr("Re-encrypting vault with new master passphrase..."), QString(), 0, 0, this);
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
            QMessageBox::information(this, tr("Passphrase Updated"), tr("Your master passphrase was changed safely."));
        } else {
            QMessageBox::warning(this, tr("Change Failed"), r.errorMessage);
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, curPass = std::move(curPass), newPass = std::move(newPass)]() mutable {
        VaultResult r = vs->changePassphrase(curPass, newPass);
        scrubMemory(curPass.data(), curPass.size());
        scrubMemory(newPass.data(), newPass.size());
        return r;
    }));
}

void ProfileWidget::onExportBackupClicked()
{
    if (!m_vaultService) {
        return;
    }

    const QString destPath = QFileDialog::getSaveFileName(
        this,
        tr("Export Encrypted Backup"),
        QStringLiteral("moodboost-backup.mbbackup"),
        tr("MoodBoost Encrypted Backup (*.mbbackup)"));
    if (destPath.isEmpty()) {
        return;
    }

    SecureByteBuffer backupPass;
    if (!promptSinglePassphrase(
            this,
            tr("Backup Passphrase"),
            tr("Enter a passphrase to encrypt this .mbbackup file (minimum 10 characters):"),
            backupPass)) {
        return;
    }

    auto* busy = new QProgressDialog(tr("Exporting encrypted backup..."), QString(), 0, 0, this);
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
            QMessageBox::information(this, tr("Backup Exported"), tr("Encrypted backup saved successfully."));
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

void ProfileWidget::onImportBackupClicked()
{
    if (!m_vaultService) {
        return;
    }

    const auto confirm = QMessageBox::warning(
        this,
        tr("Import Encrypted Backup"),
        tr("Importing a backup will verify its integrity and replace all current vault data with the backup contents. Continue?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirm != QMessageBox::Yes) {
        return;
    }

    const QString srcPath = QFileDialog::getOpenFileName(
        this,
        tr("Select Encrypted Backup"),
        QString(),
        tr("MoodBoost Encrypted Backup (*.mbbackup);;All Files (*)"));
    if (srcPath.isEmpty()) {
        return;
    }

    SecureByteBuffer backupPass;
    if (!promptSinglePassphrase(
            this,
            tr("Backup Passphrase"),
            tr("Enter the passphrase that was used to encrypt this backup file:"),
            backupPass)) {
        return;
    }

    auto* busy = new QProgressDialog(tr("Verifying and importing encrypted backup..."), QString(), 0, 0, this);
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
            loadSettingsIntoUi();
            emit aiEnabledChanged(m_settingsRepo ? m_settingsRepo->aiEnabled() : false);
            emit torChatEnabledChanged(m_settingsRepo ? m_settingsRepo->torChatEnabled() : false);
            QMessageBox::information(this, tr("Import Complete"), tr("Encrypted backup verified and imported."));
        } else {
            QMessageBox::warning(this, tr("Import Failed"), r.errorMessage);
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, srcPath, backupPass = std::move(backupPass)]() mutable {
        VaultResult r = vs->importBackup(srcPath, backupPass);
        scrubMemory(backupPass.data(), backupPass.size());
        return r;
    }));
}

void ProfileWidget::onSecureWipeClicked()
{
    if (!m_vaultService) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Secure Wipe All Data"));
    dlg.setMinimumWidth(460);
    auto* dl = new QVBoxLayout(&dlg);
    dl->setSpacing(10);

    auto* warn = new QLabel(
        tr("This permanently deletes your encrypted vault, journal entries, tasks, and settings.\n\n"
           "On SSDs and some filesystems, overwriting cannot be guaranteed. Any leftover fragments are still encrypted."),
        &dlg);
    warn->setWordWrap(true);
    dl->addWidget(warn);

    dl->addWidget(new QLabel(tr("Enter your current master passphrase:"), &dlg));
    auto* passInput = new PassphraseInputWidget(tr("Current master passphrase"), &dlg);
    dl->addWidget(passInput);

    dl->addWidget(new QLabel(tr("Type DELETE in all caps to confirm:"), &dlg));
    auto* confirmEdit = new QLineEdit(&dlg);
    confirmEdit->setAccessibleName(tr("Type DELETE to confirm wipe"));
    dl->addWidget(confirmEdit);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Wipe Forever"));
    buttons->button(QDialogButtonBox::Ok)->setProperty("danger", true);
    dl->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) {
        passInput->resetAndScrub();
        return;
    }

    SecureByteBuffer pass = passInput->extractPassphraseAndReset();
    const QString word = confirmEdit->text().trimmed();
    const VaultResult r = m_vaultService->secureWipe(pass, word);
    scrubMemory(pass.data(), pass.size());

    if (r.ok()) {
        emit vaultWipedByUser();
    } else {
        QMessageBox::warning(this, tr("Wipe Failed"), r.errorMessage);
    }
}

void ProfileWidget::onShowAboutClicked()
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
           "• Poppins Font (SIL Open Font License 1.1)<br>"
           "• Optional online media via archive.org</p>"));
}

void ProfileWidget::clearForLock()
{
    m_displayNameEdit->clear();
}

SettingsDialog::SettingsDialog(ProfileWidget* embeddedProfileSource,
                               VaultService* vaultService,
                               SettingsRepository* settingsRepo,
                               AIChatRepository* aiChatRepo,
                               ThemeService* themeService,
                               ReminderService* reminderService,
                               IdleLockService* idleLockService,
                               ModelManager* modelManager,
                               AIService* aiService,
                               TorDaemonManager* torDaemonManager,
                               QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("MoodBoost Settings"));
    resize(780, 660);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 12);

    m_profileView = new ProfileWidget(
        vaultService, settingsRepo, aiChatRepo, themeService,
        reminderService, idleLockService, modelManager, aiService, torDaemonManager, this);
    m_profileView->loadSettingsIntoUi();
    root->addWidget(m_profileView, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->setContentsMargins(16, 0, 16, 0);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);

    if (embeddedProfileSource) {
        connect(m_profileView, &ProfileWidget::aiEnabledChanged,
                embeddedProfileSource, &ProfileWidget::aiEnabledChanged);
        connect(m_profileView, &ProfileWidget::torChatEnabledChanged,
                embeddedProfileSource, &ProfileWidget::torChatEnabledChanged);
        connect(m_profileView, &ProfileWidget::vaultWipedByUser,
                embeddedProfileSource, &ProfileWidget::vaultWipedByUser);
        connect(this, &QDialog::finished, embeddedProfileSource, &ProfileWidget::loadSettingsIntoUi);
    }
}

} // namespace moodboost
