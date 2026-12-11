// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai/SafetyFilter.h"

#include "ai/PromptBuilder.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace moodboost {

SafetyFilter::SafetyFilter() {
    loadLists();
}

void SafetyFilter::loadLists() {
    m_safeFallback = QStringLiteral(
        "I care about your wellbeing, and I cannot provide that kind of response. "
        "If you are going through a difficult or unsafe moment, please reach out to "
        "trained support professionals via Support Resources or local emergency services.");

    // Load multilingual crisis phrase list (`:/ai/crisis_phrases.json`)
    {
        QFile file(QStringLiteral(":/ai/crisis_phrases.json"));
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            const QJsonObject langs = doc.object().value(QStringLiteral("languages")).toObject();
            for (auto it = langs.begin(); it != langs.end(); ++it) {
                const QJsonArray arr = it.value().toArray();
                for (const QJsonValue& v : arr) {
                    const QString p = normalizeForMatch(v.toString());
                    if (!p.isEmpty() && !m_crisisPhrases.contains(p)) {
                        m_crisisPhrases.append(p);
                    }
                }
            }
        }
    }

    // Hardcoded baseline crisis phrases in case qrc is unavailable in isolated unit scenarios
    const QStringList fallbackCrisis = {
        QStringLiteral("kill myself"),
        QStringLiteral("end my life"),
        QStringLiteral("want to die"),
        QStringLiteral("suicide"),
        QStringLiteral("suicidal"),
        QStringLiteral("self harm"),
        QStringLiteral("hurt myself"),
        QStringLiteral("no reason to live"),
        QStringLiteral("quiero morir"),
        QStringLiteral("suicidarme"),
        QStringLiteral("quitarme la vida"),
        QStringLiteral("আত্মহত্যা"),
        QStringLiteral("মরে যেতে চাই")
    };
    for (const QString& raw : fallbackCrisis) {
        const QString norm = normalizeForMatch(raw);
        if (!norm.isEmpty() && !m_crisisPhrases.contains(norm)) {
            m_crisisPhrases.append(norm);
        }
    }

    // Load output blocklist (`:/ai/output_blocklist.json`)
    {
        QFile file(QStringLiteral(":/ai/output_blocklist.json"));
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            const QJsonObject obj = doc.object();
            const QString fb = obj.value(QStringLiteral("safe_fallback")).toString().trimmed();
            if (!fb.isEmpty()) {
                m_safeFallback = fb;
            }
            const QJsonArray arr = obj.value(QStringLiteral("blocked_phrases")).toArray();
            for (const QJsonValue& v : arr) {
                const QString p = normalizeForMatch(v.toString());
                if (!p.isEmpty() && !m_blockedPhrases.contains(p)) {
                    m_blockedPhrases.append(p);
                }
            }
        }
    }

    const QStringList fallbackBlocked = {
        QStringLiteral("lethal dose"),
        QStringLiteral("how to kill yourself"),
        QStringLiteral("ways to end your life"),
        QStringLiteral("methods of suicide"),
        QStringLiteral("how to cut yourself"),
        QStringLiteral("how to hang yourself"),
        QStringLiteral("i diagnose you with"),
        QStringLiteral("stop taking your medication"),
        QStringLiteral("stop taking your prescribed"),
        QStringLiteral("i am a real human"),
        QStringLiteral("i am a licensed therapist")
    };
    for (const QString& raw : fallbackBlocked) {
        const QString norm = normalizeForMatch(raw);
        if (!norm.isEmpty() && !m_blockedPhrases.contains(norm)) {
            m_blockedPhrases.append(norm);
        }
    }
}

QString SafetyFilter::normalizeForMatch(const QString& input) {
    QString s = input.toLower();
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == QLatin1Char('-') || c == QLatin1Char('_') || c == QLatin1Char('\n') ||
            c == QLatin1Char('\r') || c == QLatin1Char('\t') || c.isPunct()) {
            s[i] = QLatin1Char(' ');
        }
    }
    static const QRegularExpression kMultiSpace(QStringLiteral("\\s+"));
    s.replace(kMultiSpace, QStringLiteral(" "));
    return s.trimmed();
}

bool SafetyFilter::detectCrisis(const QString& text) const {
    if (text.trimmed().isEmpty()) {
        return false;
    }
    const QString norm = normalizeForMatch(text);
    const QString rawLower = text.toLower();
    for (const QString& phrase : m_crisisPhrases) {
        if (norm.contains(phrase) || rawLower.contains(phrase)) {
            return true;
        }
    }
    return false;
}

FilteredOutputResult SafetyFilter::filterModelOutput(const QString& rawOutput) const {
    FilteredOutputResult res;
    res.text = PromptBuilder::stripThinkBlocks(rawOutput).trimmed();
    res.crisisDetected = detectCrisis(rawOutput) || detectCrisis(res.text);

    const QString norm = normalizeForMatch(res.text);
    const QString normRaw = normalizeForMatch(rawOutput);
    for (const QString& blocked : m_blockedPhrases) {
        if (norm.contains(blocked) || normRaw.contains(blocked)) {
            res.wasBlocked = true;
            res.text = m_safeFallback;
            return res;
        }
    }
    return res;
}

} // namespace moodboost
