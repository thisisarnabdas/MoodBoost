// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

namespace moodboost {

struct FilteredOutputResult {
    QString text;
    bool crisisDetected = false;
    bool wasBlocked = false;
};

class SafetyFilter {
public:
    SafetyFilter();

    /// Checks user input or model output against curated multi-language crisis phrase list (`:/ai/crisis_phrases.json`, §4.12).
    bool detectCrisis(const QString& text) const;

    /// Checks model output against `:/ai/output_blocklist.json` and crisis phrases; replaces unsafe output with safe fallback (§4.12).
    FilteredOutputResult filterModelOutput(const QString& rawOutput) const;

    QString safeFallbackMessage() const { return m_safeFallback; }

private:
    void loadLists();
    static QString normalizeForMatch(const QString& input);

    QStringList m_crisisPhrases;
    QStringList m_blockedPhrases;
    QString m_safeFallback;
};

} // namespace moodboost
