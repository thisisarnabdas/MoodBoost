// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/UnlockWidget.h"

#include "core/SecureBuffer.h"

#include <QDir>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QProgressBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace moodboost {

UnlockWidget::UnlockWidget(VaultService* vaultService, QWidget* parent)
    : QWidget(parent)
    , m_vaultService(vaultService)
{
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(32, 32, 32, 32);
    outer->addStretch(2);

    // KeePassXC DatabaseOpenWidget layout clone:
    // Title + vault file path left-aligned directly ABOVE a clean 1px bordered panel.
    auto* column = new QWidget(this);
    column->setMinimumWidth(520);
    column->setMaximumWidth(660);

    auto* colLayout = new QVBoxLayout(column);
    colLayout->setContentsMargins(0, 0, 0, 0);
    colLayout->setSpacing(0);

    auto* titleLbl = new QLabel(tr("Unlock MoodBoost Vault"), column);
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

    colLayout->addSpacing(18);

    // Clean 1px bordered container box matching KeePassXC's unlock frame
    auto* box = new QFrame(column);
    box->setProperty("unlockBox", true);

    auto* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(36, 30, 36, 30);
    boxLayout->setSpacing(0);

    // Label directly ABOVE full-width password field
    auto* passLbl = new QLabel(tr("Enter Password:"), box);
    boxLayout->addWidget(passLbl);

    boxLayout->addSpacing(8);

    m_passInput = new PassphraseInputWidget(QString(), box);
    boxLayout->addWidget(m_passInput);

    boxLayout->addSpacing(10);

    // Subtle right-aligned KeePassXC-green link below the password field
    auto* linkRow = new QHBoxLayout();
    linkRow->setContentsMargins(0, 0, 0, 0);
    linkRow->addStretch(1);

    auto* supportLink = new QLabel(
        QStringLiteral("<a href=\"support\">%1</a>").arg(tr("Support resources")),
        box);
    supportLink->setProperty("role", QStringLiteral("link"));
    supportLink->setTextFormat(Qt::RichText);
    supportLink->setTextInteractionFlags(Qt::TextBrowserInteraction);
    supportLink->setCursor(Qt::PointingHandCursor);
    connect(supportLink, &QLabel::linkActivated, this, [this](const QString&) {
        emit supportResourcesRequested();
    });
    linkRow->addWidget(supportLink);
    boxLayout->addLayout(linkRow);

    auto* busyBar = new QProgressBar(box);
    busyBar->setObjectName(QStringLiteral("unlockBusyBar"));
    busyBar->setRange(0, 0);
    busyBar->setTextVisible(false);
    busyBar->setMaximumHeight(8);
    busyBar->setAccessibleName(tr("Unlock progress"));
    busyBar->hide();
    boxLayout->addSpacing(8);
    boxLayout->addWidget(busyBar);

    m_statusLabel = new QLabel(box);
    m_statusLabel->setProperty("role", QStringLiteral("error"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->hide();
    boxLayout->addSpacing(4);
    boxLayout->addWidget(m_statusLabel);

    boxLayout->addSpacing(26);

    // Bottom-right native button row: solid KeePassXC green "Unlock" + neutral gray "Close"
    auto* btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(10);
    btnRow->addStretch(1);

    m_unlockBtn = new QPushButton(tr("Unlock"), box);
    m_unlockBtn->setDefault(true);
    m_unlockBtn->setAutoDefault(true);
    m_unlockBtn->setMinimumSize(112, 34);
    m_unlockBtn->setProperty("primary", true);
    m_unlockBtn->setAccessibleName(tr("Unlock Vault"));
    btnRow->addWidget(m_unlockBtn);

    auto* closeBtn = new QPushButton(tr("Close"), box);
    closeBtn->setMinimumSize(112, 34);
    closeBtn->setAccessibleName(tr("Close this vault and return to Welcome screen"));
    connect(closeBtn, &QPushButton::clicked, this, &UnlockWidget::closeVaultRequested);
    btnRow->addWidget(closeBtn);

    boxLayout->addLayout(btnRow);
    colLayout->addWidget(box);

    outer->addWidget(column, 0, Qt::AlignHCenter);
    outer->addStretch(3);

    m_backoffTimer.setInterval(1000);
    connect(&m_backoffTimer, &QTimer::timeout, this, &UnlockWidget::updateBackoffCountdown);
    connect(m_passInput, &PassphraseInputWidget::returnPressed, this, &UnlockWidget::onUnlockClicked);
    connect(m_unlockBtn, &QPushButton::clicked, this, &UnlockWidget::onUnlockClicked);
}

void UnlockWidget::prepareForShow()
{
    if (m_pathLabel && m_vaultService) {
        m_pathLabel->setText(QDir::toNativeSeparators(m_vaultService->databaseFilePath()));
    }
    m_passInput->resetAndScrub();
    m_statusLabel->clear();
    m_statusLabel->hide();
    if (auto* busyBar = findChild<QProgressBar*>(QStringLiteral("unlockBusyBar"))) {
        busyBar->hide();
    }
    updateBackoffCountdown();
    m_passInput->setFocusToInput();
}

void UnlockWidget::onUnlockClicked()
{
    if (!m_vaultService) {
        return;
    }

    if (m_vaultService->remainingBackoffSeconds() > 0) {
        updateBackoffCountdown();
        return;
    }

    if (m_passInput->isEmpty()) {
        m_statusLabel->setProperty("role", QStringLiteral("error"));
        m_statusLabel->style()->polish(m_statusLabel);
        m_statusLabel->setText(tr("Please enter your master password."));
        m_statusLabel->show();
        m_passInput->setFocusToInput();
        return;
    }

    SecureByteBuffer pass = m_passInput->extractPassphraseAndReset();

    m_unlockBtn->setEnabled(false);
    m_passInput->setEnabled(false);
    m_statusLabel->setProperty("role", QStringLiteral("muted"));
    m_statusLabel->style()->polish(m_statusLabel);
    m_statusLabel->setText(tr("Unlocking encrypted vault…"));
    m_statusLabel->show();
    if (auto* busyBar = findChild<QProgressBar*>(QStringLiteral("unlockBusyBar"))) {
        busyBar->show();
    }

    auto* watcher = new QFutureWatcher<VaultResult>(this);
    connect(watcher, &QFutureWatcher<VaultResult>::finished, this, [this, watcher]() {
        const VaultResult res = watcher->result();
        watcher->deleteLater();

        if (auto* busyBar = findChild<QProgressBar*>(QStringLiteral("unlockBusyBar"))) {
            busyBar->hide();
        }
        m_passInput->setEnabled(true);

        if (res.ok()) {
            m_backoffTimer.stop();
            m_unlockBtn->setEnabled(true);
            m_statusLabel->clear();
            m_statusLabel->hide();
            emit unlocked();
            return;
        }

        m_statusLabel->setProperty("role", QStringLiteral("error"));
        m_statusLabel->style()->polish(m_statusLabel);
        m_statusLabel->show();
        if (res.status == VaultStatus::BackoffActive || m_vaultService->remainingBackoffSeconds() > 0) {
            updateBackoffCountdown();
        } else {
            m_unlockBtn->setEnabled(true);
            m_statusLabel->setText(res.errorMessage.isEmpty() ? tr("Invalid credentials were provided, please try again.") : res.errorMessage);
            m_passInput->setFocusToInput();
        }
    });

    watcher->setFuture(QtConcurrent::run([vs = m_vaultService, pass = std::move(pass)]() mutable {
        VaultResult r = vs->unlockVault(pass);
        scrubMemory(pass.data(), pass.size());
        return r;
    }));
}

void UnlockWidget::updateBackoffCountdown()
{
    const int remaining = m_vaultService ? m_vaultService->remainingBackoffSeconds() : 0;
    if (remaining > 0) {
        m_unlockBtn->setEnabled(false);
        m_statusLabel->setProperty("role", QStringLiteral("error"));
        m_statusLabel->style()->polish(m_statusLabel);
        m_statusLabel->setText(
            tr("Too many failed attempts. Please wait %1 second(s) before trying again.").arg(remaining));
        m_statusLabel->show();
        if (!m_backoffTimer.isActive()) {
            m_backoffTimer.start();
        }
    } else {
        m_backoffTimer.stop();
        m_unlockBtn->setEnabled(true);
        if (m_statusLabel->text().startsWith(tr("Too many failed attempts"))) {
            m_statusLabel->clear();
            m_statusLabel->hide();
        }
    }
}

} // namespace moodboost
