// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/VaultSetupWidget.h"

#include "core/KeyDerivation.h"
#include "core/SecureBuffer.h"

#include <QDir>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QProgressDialog>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace moodboost {

VaultSetupWidget::VaultSetupWidget(VaultService* vaultService, QWidget* parent)
    : QWidget(parent)
    , m_vaultService(vaultService)
{
    auto* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    outerLayout->addWidget(scrollArea);

    auto* container = new QWidget(scrollArea);
    auto* centerLayout = new QVBoxLayout(container);
    centerLayout->setContentsMargins(32, 28, 32, 28);
    centerLayout->addStretch(1);

    // KeePassXC-style centered column: title + vault path above clean 1px bordered box
    auto* column = new QWidget(container);
    column->setMinimumWidth(520);
    column->setMaximumWidth(660);

    auto* colLayout = new QVBoxLayout(column);
    colLayout->setContentsMargins(0, 0, 0, 0);
    colLayout->setSpacing(0);

    auto* titleLbl = new QLabel(tr("Create Moodboost Vault"), column);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    colLayout->addWidget(titleLbl);

    colLayout->addSpacing(4);

    const QString dbPath = m_vaultService
                               ? QDir::toNativeSeparators(m_vaultService->databaseFilePath())
                               : QStringLiteral("moodboost.db");
    m_pathLabel = new QLabel(dbPath, column);
    m_pathLabel->setProperty("role", QStringLiteral("muted"));
    m_pathLabel->setWordWrap(true);
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    colLayout->addWidget(m_pathLabel);

    colLayout->addSpacing(16);

    auto* box = new QFrame(column);
    box->setProperty("unlockBox", true);

    auto* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(36, 28, 36, 28);
    boxLayout->setSpacing(0);

    auto* warningBanner = new QFrame(box);
    warningBanner->setObjectName(QStringLiteral("BannerWarning"));
    auto* warnLayout = new QVBoxLayout(warningBanner);
    warnLayout->setContentsMargins(12, 8, 12, 8);
    auto* warnLbl = new QLabel(
        tr("There is no password recovery. Losing your master password permanently locks your vault, so please keep an encrypted backup."),
        warningBanner);
    warnLbl->setWordWrap(true);
    warnLayout->addWidget(warnLbl);
    boxLayout->addWidget(warningBanner);

    boxLayout->addSpacing(16);

    // Stacked label-over-input layout matching KeePassXC's Unlock & Database Creation screens
    boxLayout->addWidget(new QLabel(tr("Display Name (optional):"), box));
    boxLayout->addSpacing(6);
    m_displayNameEdit = new QLineEdit(box);
    m_displayNameEdit->setMinimumHeight(34);
    m_displayNameEdit->setPlaceholderText(tr("Optional greeting name"));
    m_displayNameEdit->setAccessibleName(tr("Display name"));
    boxLayout->addWidget(m_displayNameEdit);

    boxLayout->addSpacing(14);

    boxLayout->addWidget(new QLabel(tr("Enter Password:"), box));
    boxLayout->addSpacing(6);
    m_passInput = new PassphraseInputWidget(tr("Minimum 10 characters"), box);
    boxLayout->addWidget(m_passInput);

    boxLayout->addSpacing(8);

    m_strengthBar = new QProgressBar(box);
    m_strengthBar->setRange(0, 100);
    m_strengthBar->setValue(0);
    m_strengthBar->setTextVisible(false);
    m_strengthBar->setMaximumHeight(8);
    m_strengthBar->setAccessibleName(tr("Passphrase strength meter"));
    boxLayout->addWidget(m_strengthBar);

    boxLayout->addSpacing(4);

    m_strengthLabel = new QLabel(tr("Enter at least 10 characters."), box);
    m_strengthLabel->setProperty("role", QStringLiteral("muted"));
    m_strengthLabel->setWordWrap(true);
    boxLayout->addWidget(m_strengthLabel);

    boxLayout->addSpacing(14);

    boxLayout->addWidget(new QLabel(tr("Repeat Password:"), box));
    boxLayout->addSpacing(6);
    m_confirmInput = new PassphraseInputWidget(tr("Repeat master password"), box);
    boxLayout->addWidget(m_confirmInput);

    m_errorLabel = new QLabel(box);
    m_errorLabel->setProperty("role", QStringLiteral("error"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->hide();
    boxLayout->addSpacing(8);
    boxLayout->addWidget(m_errorLabel);

    boxLayout->addSpacing(22);

    auto* btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(10);
    btnRow->addStretch(1);

    m_createBtn = new QPushButton(tr("Create Vault"), box);
    m_createBtn->setDefault(true);
    m_createBtn->setAutoDefault(true);
    m_createBtn->setMinimumSize(116, 34);
    m_createBtn->setProperty("primary", true);
    m_createBtn->setAccessibleName(tr("Create Encrypted Vault"));
    btnRow->addWidget(m_createBtn);

    auto* closeBtn = new QPushButton(tr("Close"), box);
    closeBtn->setMinimumSize(112, 34);
    closeBtn->setAccessibleName(tr("Cancel vault creation and return to Welcome screen"));
    connect(closeBtn, &QPushButton::clicked, this, &VaultSetupWidget::closeSetupRequested);
    btnRow->addWidget(closeBtn);

    boxLayout->addLayout(btnRow);
    colLayout->addWidget(box);

    centerLayout->addWidget(column, 0, Qt::AlignHCenter);
    centerLayout->addStretch(2);
    scrollArea->setWidget(container);

    connect(m_passInput, &PassphraseInputWidget::textChanged, this, &VaultSetupWidget::onPassphraseChanged);
    connect(m_confirmInput, &PassphraseInputWidget::textChanged, this, &VaultSetupWidget::onPassphraseChanged);
    connect(m_confirmInput, &PassphraseInputWidget::returnPressed, this, &VaultSetupWidget::onCreateClicked);
    connect(m_createBtn, &QPushButton::clicked, this, &VaultSetupWidget::onCreateClicked);
}

void VaultSetupWidget::resetForm()
{
    if (m_pathLabel && m_vaultService) {
        m_pathLabel->setText(QDir::toNativeSeparators(m_vaultService->databaseFilePath()));
    }
    if (m_displayNameEdit) {
        m_displayNameEdit->clear();
    }
    if (m_passInput) {
        m_passInput->resetAndScrub();
    }
    if (m_confirmInput) {
        m_confirmInput->resetAndScrub();
    }
    if (m_strengthBar) {
        m_strengthBar->setValue(0);
    }
    if (m_strengthLabel) {
        m_strengthLabel->setText(tr("Enter at least 10 characters."));
    }
    if (m_errorLabel) {
        m_errorLabel->clear();
        m_errorLabel->hide();
    }
    if (m_createBtn) {
        m_createBtn->setEnabled(true);
    }
}

void VaultSetupWidget::onPassphraseChanged()
{
    QString p1 = m_passInput->currentText();
    QString feedback;
    const int score = KeyDerivation::evaluatePassphraseStrength(p1, &feedback);
    m_strengthBar->setValue(score);

    const QString p2 = m_confirmInput->currentText();
    if (!p2.isEmpty() && p1 != p2) {
        m_strengthLabel->setText(tr("%1 Passwords do not match yet.").arg(feedback));
    } else {
        m_strengthLabel->setText(feedback);
    }

    if (m_errorLabel->isVisible()) {
        m_errorLabel->hide();
        m_errorLabel->clear();
    }
}

void VaultSetupWidget::onCreateClicked()
{
    if (!m_vaultService) {
        return;
    }

    const QString p1 = m_passInput->currentText();
    const QString p2 = m_confirmInput->currentText();
    if (p1.size() < 10) {
        m_errorLabel->setText(tr("Master password must be at least 10 characters long."));
        m_errorLabel->show();
        m_passInput->setFocusToInput();
        return;
    }
    if (p1 != p2) {
        m_errorLabel->setText(tr("Passwords do not match. Please re-enter them carefully."));
        m_errorLabel->show();
        m_confirmInput->setFocusToInput();
        return;
    }

    const QString displayName = m_displayNameEdit->text().trimmed();
    SecureByteBuffer pass = m_passInput->extractPassphraseAndReset();
    m_confirmInput->resetAndScrub();
    m_errorLabel->hide();

    m_createBtn->setEnabled(false);
    m_displayNameEdit->setEnabled(false);

    auto* busy = new QProgressDialog(
        tr("Deriving encryption key and initializing your encrypted vault…"),
        QString(),
        0,
        0,
        this);
    busy->setWindowTitle(tr("Creating Vault"));
    busy->setWindowModality(Qt::ApplicationModal);
    busy->setCancelButton(nullptr);
    busy->setMinimumDuration(0);
    busy->show();

    auto* watcher = new QFutureWatcher<VaultResult>(this);
    connect(watcher, &QFutureWatcher<VaultResult>::finished, this, [this, watcher, busy]() {
        const VaultResult res = watcher->result();
        watcher->deleteLater();
        busy->close();
        busy->deleteLater();

        m_createBtn->setEnabled(true);
        m_displayNameEdit->setEnabled(true);

        if (res.ok()) {
            resetForm();
            emit vaultCreated();
        } else {
            m_errorLabel->setText(res.errorMessage.isEmpty() ? tr("Failed to create vault.") : res.errorMessage);
            m_errorLabel->show();
            m_passInput->setFocusToInput();
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, pass = std::move(pass), displayName]() mutable {
        VaultResult r = vs->createVault(pass, displayName);
        scrubMemory(pass.data(), pass.size());
        return r;
    }));
}

} // namespace moodboost
