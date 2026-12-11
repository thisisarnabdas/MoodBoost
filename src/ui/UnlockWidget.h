// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/VaultService.h"
#include "ui/PassphraseInputWidget.h"

#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

namespace moodboost {

class UnlockWidget : public QWidget {
    Q_OBJECT

public:
    explicit UnlockWidget(VaultService* vaultService, QWidget* parent = nullptr);

    void prepareForShow();

signals:
    void unlocked();
    void closeVaultRequested();
    void supportResourcesRequested();

private slots:
    void onUnlockClicked();
    void updateBackoffCountdown();

private:
    VaultService* m_vaultService = nullptr;
    QLabel* m_pathLabel = nullptr;
    PassphraseInputWidget* m_passInput = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_unlockBtn = nullptr;
    QTimer m_backoffTimer;
};

} // namespace moodboost
