// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/VaultService.h"
#include "ui/PassphraseInputWidget.h"

#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>

namespace moodboost {

class VaultSetupWidget : public QWidget {
    Q_OBJECT

public:
    explicit VaultSetupWidget(VaultService* vaultService, QWidget* parent = nullptr);

    void resetForm();

signals:
    void vaultCreated();
    void closeSetupRequested();
    void supportResourcesRequested();

private slots:
    void onPassphraseChanged();
    void onCreateClicked();

private:
    VaultService* m_vaultService = nullptr;
    QLabel* m_pathLabel = nullptr;
    QLineEdit* m_displayNameEdit = nullptr;
    PassphraseInputWidget* m_passInput = nullptr;
    PassphraseInputWidget* m_confirmInput = nullptr;
    QProgressBar* m_strengthBar = nullptr;
    QLabel* m_strengthLabel = nullptr;
    QLabel* m_errorLabel = nullptr;
    QPushButton* m_createBtn = nullptr;
};

} // namespace moodboost
