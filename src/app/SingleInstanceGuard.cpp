// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/SingleInstanceGuard.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>

namespace moodboost {

SingleInstanceGuard::SingleInstanceGuard(const QString& appDataDir, QObject* parent)
    : QObject(parent)
{
    m_appDataDir = appDataDir.trimmed().isEmpty()
                       ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                       : appDataDir;
    QDir().mkpath(m_appDataDir);

    const QByteArray dirHash = QCryptographicHash::hash(
        QDir::cleanPath(m_appDataDir).toUtf8(),
        QCryptographicHash::Sha256);
    m_serverName = QStringLiteral("moodboost-") + QString::fromLatin1(dirHash.toHex().left(24));

    const QString lockPath = QDir(m_appDataDir).filePath(QStringLiteral("moodboost.lock"));
    m_lockFile = std::make_unique<QLockFile>(lockPath);
    m_lockFile->setStaleLockTime(0);
}

SingleInstanceGuard::~SingleInstanceGuard()
{
    m_server.close();
    if (m_lockFile && m_lockFile->isLocked()) {
        m_lockFile->unlock();
    }
}

bool SingleInstanceGuard::tryAcquireOrNotifyExisting()
{
    if (m_lockFile && m_lockFile->tryLock(100)) {
        QLocalServer::removeServer(m_serverName);
        if (m_server.listen(m_serverName)) {
            connect(&m_server, &QLocalServer::newConnection, this, [this]() {
                while (QLocalSocket* client = m_server.nextPendingConnection()) {
                    connect(client, &QLocalSocket::readyRead, this, [this, client]() {
                        const QByteArray payload = client->readAll();
                        if (payload.contains("raise")) {
                            emit raiseRequested();
                        }
                        client->disconnectFromServer();
                    });
                    connect(client, &QLocalSocket::disconnected, client, &QLocalSocket::deleteLater);
                    if (client->bytesAvailable() > 0) {
                        const QByteArray payload = client->readAll();
                        if (payload.contains("raise")) {
                            emit raiseRequested();
                        }
                        client->disconnectFromServer();
                    }
                }
            });
        }
        return true;
    }

    QLocalSocket socket;
    socket.connectToServer(m_serverName);
    if (socket.waitForConnected(500)) {
        socket.write("raise\n");
        socket.flush();
        socket.waitForBytesWritten(500);
        socket.disconnectFromServer();
    }
    return false;
}

} // namespace moodboost
