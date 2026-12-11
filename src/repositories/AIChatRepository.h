// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QVector>

namespace moodboost {

class AIChatRepository : public QObject {
    Q_OBJECT

public:
    explicit AIChatRepository(Database& db, QObject* parent = nullptr);

    qint64 createConversation(const QString& title);
    bool renameConversation(qint64 id, const QString& newTitle);
    bool deleteConversation(qint64 id);
    bool clearAllHistory();

    QVector<AIConversation> fetchConversations() const;
    qint64 appendMessage(qint64 conversationId, const QString& role, const QString& content);
    QVector<AIMessage> fetchMessages(qint64 conversationId) const;

signals:
    void conversationsChanged();

private:
    Database& m_db;
};

} // namespace moodboost
