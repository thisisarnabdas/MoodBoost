// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/WelcomeWidget.h"

#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QVBoxLayout>

namespace moodboost {

WelcomeWidget::WelcomeWidget(VaultService* vaultService, QWidget* parent)
    : QWidget(parent)
    , m_vaultService(vaultService)
{
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(32, 32, 32, 32);
    outer->addStretch(2);

    auto* column = new QWidget(this);
    column->setMinimumWidth(520);
    column->setMaximumWidth(680);

    auto* colLayout = new QVBoxLayout(column);
    colLayout->setContentsMargins(0, 0, 0, 0);
    colLayout->setSpacing(0);

    // Centered MoodBoost Qt-style logo + KeePassXC Welcome heading
    auto* logoLbl = new QLabel(column);
    logoLbl->setAlignment(Qt::AlignCenter);
    logoLbl->setPixmap(QIcon(QStringLiteral(":/icons/app_logo.png")).pixmap(68, 68));
    colLayout->addWidget(logoLbl);

    colLayout->addSpacing(12);

    auto* titleLbl = new QLabel(tr("Welcome to MoodBoost"), column);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    titleLbl->setAlignment(Qt::AlignCenter);
    colLayout->addWidget(titleLbl);

    colLayout->addSpacing(4);

    auto* subLbl = new QLabel(
        tr("Private, encrypted mood journal and wellness vault (SQLCipher AES-256 + Argon2id)"),
        column);
    subLbl->setProperty("role", QStringLiteral("muted"));
    subLbl->setAlignment(Qt::AlignCenter);
    subLbl->setWordWrap(true);
    colLayout->addWidget(subLbl);

    colLayout->addSpacing(24);

    // KeePassXC-style clean bordered action panel
    auto* box = new QFrame(column);
    box->setProperty("unlockBox", true);

    auto* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(32, 28, 32, 28);
    boxLayout->setSpacing(16);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);

    auto* openBtn = new QPushButton(tr("Open existing vault…"), box);
    openBtn->setProperty("primary", true);
    openBtn->setMinimumHeight(36);
    openBtn->setCursor(Qt::PointingHandCursor);
    openBtn->setAccessibleName(tr("Open an existing MoodBoost encrypted vault file"));

    auto* createBtn = new QPushButton(tr("Create new vault…"), box);
    createBtn->setMinimumHeight(36);
    createBtn->setCursor(Qt::PointingHandCursor);
    createBtn->setAccessibleName(tr("Create a new MoodBoost encrypted vault"));

    auto* importBtn = new QPushButton(tr("Import backup…"), box);
    importBtn->setMinimumHeight(36);
    importBtn->setCursor(Qt::PointingHandCursor);
    importBtn->setAccessibleName(tr("Restore from an encrypted .mbbackup file"));

    btnRow->addWidget(openBtn, 1);
    btnRow->addWidget(createBtn, 1);
    btnRow->addWidget(importBtn, 1);
    boxLayout->addLayout(btnRow);

    m_recentHeader = new QLabel(tr("Recent Vaults:"), box);
    m_recentHeader->setProperty("role", QStringLiteral("sectionLabel"));
    boxLayout->addWidget(m_recentHeader);

    m_recentList = new QListWidget(box);
    m_recentList->setMaximumHeight(160);
    m_recentList->setCursor(Qt::PointingHandCursor);
    m_recentList->setAccessibleName(tr("Recently opened MoodBoost vaults"));
    boxLayout->addWidget(m_recentList);

    colLayout->addWidget(box);
    outer->addWidget(column, 0, Qt::AlignHCenter);
    outer->addStretch(3);

    connect(createBtn, &QPushButton::clicked, this, &WelcomeWidget::createNewVaultRequested);
    connect(openBtn, &QPushButton::clicked, this, &WelcomeWidget::openExistingVaultRequested);
    connect(importBtn, &QPushButton::clicked, this, &WelcomeWidget::importBackupRequested);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item) {
            const QString path = item->data(Qt::UserRole).toString();
            if (!path.isEmpty()) {
                emit openRecentVaultRequested(path);
            }
        }
    });
    connect(m_recentList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item) {
            const QString path = item->data(Qt::UserRole).toString();
            if (!path.isEmpty()) {
                emit openRecentVaultRequested(path);
            }
        }
    });

    refreshRecentVaults();
}

void WelcomeWidget::refreshRecentVaults()
{
    m_recentList->clear();
    if (!m_vaultService) {
        m_recentHeader->hide();
        m_recentList->hide();
        return;
    }

    const QStringList recents = m_vaultService->recentVaultPaths();
    for (const QString& path : recents) {
        const QFileInfo fi(path);
        auto* item = new QListWidgetItem(
            QStringLiteral("%1   —   %2").arg(fi.fileName(), QDir::toNativeSeparators(path)),
            m_recentList);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
    }

    const bool hasAny = !recents.isEmpty();
    m_recentHeader->setVisible(hasAny);
    m_recentList->setVisible(hasAny);
}

} // namespace moodboost
