// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/VaultService.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QWidget>

namespace moodboost {

/// KeePassXC-style Start / Welcome screen shown when no database is currently open
/// (e.g., after clicking "Close" on the Unlock screen or "Vault -> Close Vault").
class WelcomeWidget : public QWidget {
    Q_OBJECT

public:
    explicit WelcomeWidget(VaultService* vaultService, QWidget* parent = nullptr);

    void refreshRecentVaults();

signals:
    void createNewVaultRequested();
    void openExistingVaultRequested();
    void importBackupRequested();
    void openRecentVaultRequested(const QString& dbFilePath);

private:
    VaultService* m_vaultService = nullptr;
    QLabel* m_recentHeader = nullptr;
    QListWidget* m_recentList = nullptr;
};

} // namespace moodboost
