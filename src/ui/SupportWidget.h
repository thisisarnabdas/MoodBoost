// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "repositories/SettingsRepository.h"

#include <QComboBox>
#include <QVBoxLayout>
#include <QWidget>

namespace moodboost {

class SupportWidget : public QWidget {
    Q_OBJECT

public:
    explicit SupportWidget(SettingsRepository* settingsRepo = nullptr, QWidget* parent = nullptr);

    void refreshForCountry(const QString& countryCode = QString());

private:
    void populateCards(const QString& countryCode);

    SettingsRepository* m_settingsRepo = nullptr;
    QComboBox* m_countryCombo = nullptr;
    QWidget* m_cardsContainer = nullptr;
    QVBoxLayout* m_cardsLayout = nullptr;
    QString m_fallbackUrl;
    QString m_fallbackLabel;
};

} // namespace moodboost
