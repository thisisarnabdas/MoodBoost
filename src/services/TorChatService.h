// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>
#include <QtGlobal>

namespace moodboost {

struct TorChatConfig {
    QString socksHost = QStringLiteral("127.0.0.1");
    quint16 socksPort = 9050;
    QString onionHost = QStringLiteral(MOODBOOST_TOR_CHAT_HOST);
    quint16 onionPort = static_cast<quint16>(MOODBOOST_TOR_CHAT_PORT);
    bool useTls = false;
};

struct TorChatMessage {
    enum class Kind {
        Peer,
        Self,
        System
    };

    Kind kind = Kind::Peer;
    QString sender;
    QString content;
    qint64 timestampMs = 0;
};

/// Privacy-first Tor-routed anonymous fixed group chat client (IRC over Tor SOCKS5h `.onion`).
///
/// Security & Privacy invariants:
/// - Strictly manual opt-in (disabled by default; makes zero connections while disabled).
/// - Fail-closed Tor routing: refuses clearnet endpoints and forces SOCKS5h with remote
///   hostname lookup (`QNetworkProxy::HostNameLookupCapability`) so DNS never leaks locally.
/// - Ephemeral random wellness handle generated via Botan System_RNG (zero correlation to vault identity).
/// - Fixed group channel (`#moodboost-community`) auto-joined by all users upon registration.
/// - Zero disk persistence: all messages and participant lists exist strictly in RAM and clear on disconnect/lock.
class TorChatService : public QObject {
    Q_OBJECT

public:
    enum class ConnectionState {
        Disconnected,
        ProbingTor,
        Connecting,
        Registering,
        Joined,
        Error
    };
    Q_ENUM(ConnectionState)

    explicit TorChatService(QObject* parent = nullptr);
    ~TorChatService() override;

    static QString fixedChannel();
    static bool isValidOnionHost(const QString& host);
    static QString generateAnonymousNickname();
    static QString sanitizeOutgoingText(const QString& raw);

    /// Performs a synchronous SOCKS5 handshake probe against `host:port` (run on worker thread from UI).
    static bool probeTorSocksProxy(const QString& host,
                                   quint16 port,
                                   int timeoutMs = 1500,
                                   QString* detailsOut = nullptr);

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    ConnectionState state() const { return m_state; }
    bool isJoined() const { return m_state == ConnectionState::Joined; }
    QString currentNickname() const { return m_nickname; }
    QStringList participants() const;
    QString lastStatusDetail() const { return m_lastStatusDetail; }
    quint16 activeSocksPort() const { return m_activeSocksPort; }

    void connectToGroupChat(const TorChatConfig& config);
    void disconnectAndClear();
    bool sendGroupMessage(const QString& text);
    QString rotateAnonymousNickname();

    /// Strictly for automated unit tests: connects directly to a local loopback mock IRC server.
    void connectLoopbackForTest(quint16 loopbackPort, const QString& fixedNickname = QString());

signals:
    void stateChanged(moodboost::TorChatService::ConnectionState state, const QString& statusDetail);
    void nicknameChanged(const QString& nickname);
    void messageReceived(const moodboost::TorChatMessage& message);
    void participantsChanged(const QStringList& participants);

private slots:
    void onSocketConnected();
    void onSocketReadyRead();
    void onSocketDisconnected();
    void onSocketErrorOccurred(QAbstractSocket::SocketError socketError);
    void onKeepaliveTimeout();

private:
    void setState(ConnectionState newState, const QString& detail);
    void openTorSocket(const TorChatConfig& config, quint16 resolvedSocksPort);
    void sendRawLine(const QString& line);
    void processIrcLine(const QString& line);
    void emitSystemMessage(const QString& text);
    void emitParticipantsSnapshot();
    void cleanupSocket();

    bool m_enabled = false;
    ConnectionState m_state = ConnectionState::Disconnected;
    QString m_lastStatusDetail;
    TorChatConfig m_config;
    quint16 m_activeSocksPort = 9050;
    quint64 m_connectGeneration = 0;

    QTcpSocket* m_socket = nullptr;
    QByteArray m_readBuffer;
    QTimer m_keepaliveTimer;

    QString m_nickname;
    QString m_lastRelayError;
    int m_nickRetryCount = 0;
    bool m_joinSent = false;
    bool m_receivingNames = false;
    QSet<QString> m_participants;
};

} // namespace moodboost
