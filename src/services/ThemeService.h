// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QTranslator>

namespace moodboost {

class ThemeService : public QObject {
    Q_OBJECT

public:
    explicit ThemeService(QObject* parent = nullptr);

    /// Loads bundled Poppins (and optional fallback fonts) from qrc.
    void initializeFonts();

    /// Applies theme ("light", "dark", "system"), text scale (85..150%), and language translator.
    void applyUiPrefs(const VaultUiPrefs& prefs, bool emitConfirmation = false);

    VaultUiPrefs currentPrefs() const { return m_prefs; }
    bool isEffectiveDark() const;

signals:
    void themeChanged(bool isDark, const QString& themeMode, bool userInitiated);
    void languageChanged(const QString& languageCode);

private:
    void applyStylesheetAndFont();
    void applyLanguage(const QString& langCode);

    VaultUiPrefs m_prefs;
    QString m_baseFontFamily;
    QTranslator m_translator;
    bool m_translatorInstalled = false;
};

} // namespace moodboost
