// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/AffirmationService.h"

#include "ai/AIService.h"
#include "core/Types.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSharedPointer>
#include <QTimer>

namespace moodboost {

namespace {

constexpr int kAiAffirmationTimeoutMs = 10000;

QString stripSurroundingQuotes(QString text) {
    text = text.trimmed();
    auto isQuoteChar = [](QChar ch) {
        return ch == QLatin1Char('"') || ch == QLatin1Char('\'')
               || ch == QChar(0x201C) || ch == QChar(0x201D)
               || ch == QChar(0x2018) || ch == QChar(0x2019);
    };
    while (text.size() >= 2 && isQuoteChar(text.front()) && isQuoteChar(text.back())) {
        text = text.mid(1, text.size() - 2).trimmed();
    }
    while (!text.isEmpty() && isQuoteChar(text.front())) {
        text.remove(0, 1);
        text = text.trimmed();
    }
    while (!text.isEmpty() && isQuoteChar(text.back())) {
        text.chop(1);
        text = text.trimmed();
    }
    return text;
}

} // namespace

AffirmationService::AffirmationService(QObject* parent)
    : QObject(parent) {
    loadFromResource();
}

void AffirmationService::loadFromResource() {
    m_byGroup.clear();

    QFile file(QStringLiteral(":/content/affirmations.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) {
        return;
    }

    const QJsonArray arr = doc.array();
    for (const QJsonValue& val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString group = obj.value(QStringLiteral("group")).toString().trimmed().toLower();
        const QString text = obj.value(QStringLiteral("text")).toString().trimmed();
        if (!group.isEmpty() && !text.isEmpty()) {
            m_byGroup[group].append(text);
        }
    }
}

QString AffirmationService::groupForMoodKey(const QString& moodKey) {
    const QString key = moodKey.trimmed().toLower();
    if (const auto def = findMoodDefinition(key)) {
        return def->affirmationGroup;
    }
    return QStringLiteral("balance");
}

QString AffirmationService::dailyCuratedAffirmation(const QString& latestMoodKey, const QDate& date) const {
    const QString group = groupForMoodKey(latestMoodKey);
    QStringList list = m_byGroup.value(group);
    if (list.isEmpty()) {
        list = m_byGroup.value(QStringLiteral("balance"));
    }
    if (list.isEmpty() && !m_byGroup.isEmpty()) {
        list = m_byGroup.constBegin().value();
    }
    if (list.isEmpty()) {
        return tr("You are doing the best you can, and that is enough today.");
    }

    const quint64 seed = static_cast<quint64>(qHash(group)) ^ static_cast<quint64>(date.toJulianDay());
    const qsizetype index = static_cast<qsizetype>(seed % static_cast<quint64>(list.size()));
    return list.at(index);
}

QString AffirmationService::refreshCuratedAffirmation(const QString& latestMoodKey) {
    const QString group = groupForMoodKey(latestMoodKey);
    QStringList list = m_byGroup.value(group);
    if (list.isEmpty()) {
        list = m_byGroup.value(QStringLiteral("balance"));
    }
    if (list.isEmpty() && !m_byGroup.isEmpty()) {
        list = m_byGroup.constBegin().value();
    }
    if (list.isEmpty()) {
        return tr("You are doing the best you can, and that is enough today.");
    }

    ++m_refreshCounter;
    const quint64 seed =
        (static_cast<quint64>(qHash(group)) ^ static_cast<quint64>(QDate::currentDate().toJulianDay())) +
        static_cast<quint64>(m_refreshCounter);
    const qsizetype index = static_cast<qsizetype>(seed % static_cast<quint64>(list.size()));
    return list.at(index);
}

void AffirmationService::requestAffirmation(const QString& latestMoodKey, bool preferAi, AIService* aiService) {
    if (!preferAi || !aiService || !aiService->isEnabled() || !aiService->isModelReadyOnDisk()) {
        emit affirmationReady(dailyCuratedAffirmation(latestMoodKey), false);
        return;
    }

    QString moodLabel = latestMoodKey.trimmed();
    if (const auto def = findMoodDefinition(moodLabel.toLower())) {
        moodLabel = def->label;
    } else if (moodLabel.isEmpty()) {
        moodLabel = QStringLiteral("Neutral");
    }

    const quint64 reqId = aiService->requestAffirmation(moodLabel);
    if (reqId == 0) {
        emit affirmationReady(dailyCuratedAffirmation(latestMoodKey), false);
        return;
    }

    auto completed = QSharedPointer<bool>::create(false);
    auto* timeoutTimer = new QTimer(this);
    timeoutTimer->setSingleShot(true);

    auto conns = QSharedPointer<QVector<QMetaObject::Connection>>::create();
    auto cleanup = [completed, timeoutTimer, conns]() {
        *completed = true;
        for (const QMetaObject::Connection& c : *conns) {
            QObject::disconnect(c);
        }
        conns->clear();
        timeoutTimer->stop();
        timeoutTimer->deleteLater();
    };

    conns->append(connect(aiService, &AIService::affirmationFinished, this,
                          [this, reqId, latestMoodKey, completed, cleanup](quint64 finishedId, const QString& text) {
                              if (finishedId != reqId || *completed) {
                                  return;
                              }
                              cleanup();
                              const QString trimmed = stripSurroundingQuotes(text);
                              if (trimmed.isEmpty()) {
                                  emit affirmationReady(dailyCuratedAffirmation(latestMoodKey), false);
                              } else {
                                  emit affirmationReady(trimmed, true);
                              }
                          }));

    conns->append(connect(aiService, &AIService::requestFailed, this,
                          [this, reqId, latestMoodKey, completed, cleanup](quint64 failedId, const QString&) {
                              if (failedId != reqId || *completed) {
                                  return;
                              }
                              cleanup();
                              emit affirmationReady(dailyCuratedAffirmation(latestMoodKey), false);
                          }));

    conns->append(connect(timeoutTimer, &QTimer::timeout, this,
                          [this, latestMoodKey, completed, cleanup]() {
                              if (*completed) {
                                  return;
                              }
                              cleanup();
                              emit affirmationReady(dailyCuratedAffirmation(latestMoodKey), false);
                          }));

    timeoutTimer->start(kAiAffirmationTimeoutMs);
}

int AffirmationService::totalLoadedCount() const {
    int total = 0;
    for (auto it = m_byGroup.cbegin(); it != m_byGroup.cend(); ++it) {
        total += static_cast<int>(it.value().size());
    }
    return total;
}

} // namespace moodboost
