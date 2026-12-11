// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/AIChatRepository.h"

#include <cstdint>

namespace moodboost {

AIChatRepository::AIChatRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

qint64 AIChatRepository::createConversation(const QString& title) {
    if (!m_db.isOpen()) {
        return 0;
    }

    const qint64 now = currentUtcMs();
    const QString cleanTitle = title.trimmed().isEmpty() ? QStringLiteral("New Conversation") : title.trimmed();

    SQLite::Statement q(
        m_db.handle(),
        "INSERT INTO ai_conversations (title, created_at, updated_at) VALUES (?, ?, ?)");
    q.bind(1, cleanTitle.toStdString());
    q.bind(2, static_cast<int64_t>(now));
    q.bind(3, static_cast<int64_t>(now));
    q.exec();

    const qint64 id = m_db.handle().getLastInsertRowid();
    emit conversationsChanged();
    return id;
}

bool AIChatRepository::renameConversation(qint64 id, const QString& newTitle) {
    if (!m_db.isOpen() || id <= 0) {
        return false;
    }

    const QString cleanTitle = newTitle.trimmed();
    if (cleanTitle.isEmpty()) {
        return false;
    }

    const qint64 now = currentUtcMs();
    SQLite::Statement q(
        m_db.handle(),
        "UPDATE ai_conversations SET title = ?, updated_at = ? WHERE id = ?");
    q.bind(1, cleanTitle.toStdString());
    q.bind(2, static_cast<int64_t>(now));
    q.bind(3, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit conversationsChanged();
        return true;
    }
    return false;
}

bool AIChatRepository::deleteConversation(qint64 id) {
    if (!m_db.isOpen() || id <= 0) {
        return false;
    }

    SQLite::Transaction tx(m_db.handle());
    {
        SQLite::Statement delMsgs(m_db.handle(), "DELETE FROM ai_messages WHERE conversation_id = ?");
        delMsgs.bind(1, static_cast<int64_t>(id));
        delMsgs.exec();
    }

    int deletedConv = 0;
    {
        SQLite::Statement delConv(m_db.handle(), "DELETE FROM ai_conversations WHERE id = ?");
        delConv.bind(1, static_cast<int64_t>(id));
        deletedConv = delConv.exec();
    }

    if (deletedConv > 0) {
        tx.commit();
        emit conversationsChanged();
        return true;
    }
    return false;
}

bool AIChatRepository::clearAllHistory() {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Transaction tx(m_db.handle());
    m_db.handle().exec("DELETE FROM ai_messages");
    m_db.handle().exec("DELETE FROM ai_conversations");
    tx.commit();

    emit conversationsChanged();
    return true;
}

QVector<AIConversation> AIChatRepository::fetchConversations() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, title, created_at, updated_at "
        "FROM ai_conversations ORDER BY updated_at DESC, id DESC");

    QVector<AIConversation> result;
    while (q.executeStep()) {
        AIConversation conv;
        conv.id = q.getColumn(0).getInt64();
        conv.title = QString::fromStdString(q.getColumn(1).getString());
        conv.createdAt = q.getColumn(2).getInt64();
        conv.updatedAt = q.getColumn(3).getInt64();
        result.append(conv);
    }
    return result;
}

qint64 AIChatRepository::appendMessage(qint64 conversationId, const QString& role, const QString& content) {
    if (!m_db.isOpen() || conversationId <= 0) {
        return 0;
    }

    const qint64 now = currentUtcMs();
    SQLite::Transaction tx(m_db.handle());

    SQLite::Statement ins(
        m_db.handle(),
        "INSERT INTO ai_messages (conversation_id, role, content, created_at) VALUES (?, ?, ?, ?)");
    ins.bind(1, static_cast<int64_t>(conversationId));
    ins.bind(2, role.toStdString());
    ins.bind(3, content.toStdString());
    ins.bind(4, static_cast<int64_t>(now));
    ins.exec();

    const qint64 msgId = m_db.handle().getLastInsertRowid();

    SQLite::Statement upd(
        m_db.handle(),
        "UPDATE ai_conversations SET updated_at = ? WHERE id = ?");
    upd.bind(1, static_cast<int64_t>(now));
    upd.bind(2, static_cast<int64_t>(conversationId));
    upd.exec();

    tx.commit();
    emit conversationsChanged();
    return msgId;
}

QVector<AIMessage> AIChatRepository::fetchMessages(qint64 conversationId) const {
    if (!m_db.isOpen() || conversationId <= 0) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, conversation_id, role, content, created_at "
        "FROM ai_messages WHERE conversation_id = ? ORDER BY created_at ASC, id ASC");
    q.bind(1, static_cast<int64_t>(conversationId));

    QVector<AIMessage> result;
    while (q.executeStep()) {
        AIMessage msg;
        msg.id = q.getColumn(0).getInt64();
        msg.conversationId = q.getColumn(1).getInt64();
        msg.role = QString::fromStdString(q.getColumn(2).getString());
        msg.content = QString::fromStdString(q.getColumn(3).getString());
        msg.createdAt = q.getColumn(4).getInt64();
        result.append(msg);
    }
    return result;
}

} // namespace moodboost
