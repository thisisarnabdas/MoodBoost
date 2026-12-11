// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QTranslator>

class QAbstractButton;
class QAction;
class QLabel;
class QListWidgetItem;

namespace moodboost {

class ThemeService : public QObject {
    Q_OBJECT

public:
    explicit ThemeService(QObject* parent = nullptr);

    /// Loads native OS font family.
    void initializeFonts();

    /// Applies theme ("light", "dark", "system"), text scale (85..150%), and language translator.
    void applyUiPrefs(const VaultUiPrefs& prefs, bool emitConfirmation = false);

    VaultUiPrefs currentPrefs() const { return m_prefs; }
    bool isEffectiveDark() const;

    /// Global current effective dark-mode state for themed monochrome SVG icon rendering.
    static bool isDarkThemeActive();

    /// Renders a uniform monochrome outline SVG tinted to ash white (#D8D8D8) in Dark Mode
    /// or charcoal (#2B2B2B) in Light Mode, with pure white (#FFFFFF) for selected states.
    static QIcon themedIcon(const QString& svgResourcePath, bool darkMode);
    static QIcon themedIcon(const QString& svgResourcePath);
    static QPixmap themedPixmap(const QString& svgResourcePath, int sizePx, bool darkMode);
    static QPixmap themedPixmap(const QString& svgResourcePath, int sizePx);

    /// Assigns a themed SVG icon and records its resource path so ThemeService automatically
    /// re-tints it whenever the user switches between Light, Dark, and Automatic themes.
    static void setThemedIcon(QAbstractButton* button, const QString& svgResourcePath);
    static void setThemedIcon(QAction* action, const QString& svgResourcePath);
    static void setThemedIcon(QListWidgetItem* item, const QString& svgResourcePath);
    static void setThemedIconPixmap(QLabel* label, const QString& svgResourcePath, int sizePx);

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
