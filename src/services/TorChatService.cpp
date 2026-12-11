// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/TorChatService.h"

#include "core/Types.h"

#include <QFutureWatcher>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QSslSocket>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <array>
#include <botan/system_rng.h>

namespace moodboost {

namespace {

constexpr int kMaxOutgoingChars = 400;
constexpr int kMaxNickRetries = 5;
constexpr int kKeepaliveIntervalMs = 90 * 1000;

QString extractNickFromPrefix(const QString& prefix)
{
    const int bangIdx = prefix.indexOf(QLatin1Char('!'));
    return (bangIdx > 0) ? prefix.left(bangIdx) : prefix;
}

QString stripNickModePrefixes(QString nick)
{
    while (!nick.isEmpty()) {
        const QChar c = nick.at(0);
        if (c == QLatin1Char('@') || c == QLatin1Char('+') || c == QLatin1Char('%')
            || c == QLatin1Char('~') || c == QLatin1Char('&')) {
            nick.remove(0, 1);
        } else {
            break;
        }
    }
    return nick;
}

bool isLoopbackHost(const QString& host)
{
    const QString h = host.trimmed().toLower();
    if (h == QLatin1String("localhost") || h == QLatin1String("127.0.0.1") || h == QLatin1String("::1")) {
        return true;
    }
    QHostAddress addr;
    return addr.setAddress(h) && addr.isLoopback();
}

struct TorProbeOutcome {
    bool ok = false;
    quint16 resolvedPort = 0;
    QString detail;
};

} // namespace

TorChatService::TorChatService(QObject* parent)
    : QObject(parent)
    , m_nickname(generateAnonymousNickname())
{
    m_keepaliveTimer.setInterval(kKeepaliveIntervalMs);
    connect(&m_keepaliveTimer, &QTimer::timeout, this, &TorChatService::onKeepaliveTimeout);
}

TorChatService::~TorChatService()
{
    disconnectAndClear();
}

QString TorChatService::fixedChannel()
{
    QString ch = QStringLiteral(MOODBOOST_TOR_CHAT_CHANNEL).trimmed();
    if (ch.isEmpty()) {
        ch = QStringLiteral("#moodboost-community");
    }
    if (!ch.startsWith(QLatin1Char('#'))) {
        ch.prepend(QLatin1Char('#'));
    }
    return ch;
}

bool TorChatService::isValidOnionHost(const QString& host)
{
    const QString trimmed = host.trimmed().toLower();
    // Enforce Tor v3 onion hostname format (56-char base32 address, optional valid subdomains)
    static const QRegularExpression kOnionV3Re(
        QStringLiteral(R"(^(?:[a-z0-9-]+\.)*[a-z2-7]{56}\.onion$)"));
    return kOnionV3Re.match(trimmed).hasMatch();
}

QString TorChatService::generateAnonymousNickname()
{
    static constexpr std::array<const char*, 16> kAdjectives = {
        "Calm", "Quiet", "Gentle", "Kind", "Warm", "Still", "Clear", "Soft",
        "Bright", "Brave", "Steady", "Mindful", "Serene", "Hopeful", "Peaceful", "Open"
    };
    static constexpr std::array<const char*, 16> kNouns = {
        "Owl", "Fern", "Pine", "River", "Breeze", "Meadow", "Cedar", "Cloud",
        "Wren", "Moss", "Brook", "Willow", "Star", "Harbor", "Lark", "Grove"
    };

    std::array<uint8_t, 4> rnd{};
    Botan::System_RNG().randomize(rnd.data(), rnd.size());

    const char* adj = kAdjectives[rnd[0] % kAdjectives.size()];
    const char* noun = kNouns[rnd[1] % kNouns.size()];
    const unsigned int num = 100U + ((static_cast<unsigned int>(rnd[2]) << 8U) | rnd[3]) % 900U;
    return QStringLiteral("%1%2%3")
        .arg(QLatin1String(adj))
        .arg(QLatin1String(noun))
        .arg(num);
}

QString TorChatService::sanitizeOutgoingText(const QString& raw)
{
    QString out;
    out.reserve(qMin(raw.size(), kMaxOutgoingChars));
    for (const QChar ch : raw) {
        if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n') || ch == QLatin1Char('\0')) {
            out.append(QLatin1Char(' '));
        } else {
            out.append(ch);
        }
        if (out.size() >= kMaxOutgoingChars) {
            break;
        }
    }
    return out.trimmed();
}

bool TorChatService::probeTorSocksProxy(const QString& host,
                                        quint16 port,
                                        int timeoutMs,
                                        QString* detailsOut)
{
    const QString cleanHost = host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : host.trimmed();
    QTcpSocket probe;
    probe.setProxy(QNetworkProxy::NoProxy);
    probe.connectToHost(cleanHost, port);
    if (!probe.waitForConnected(timeoutMs)) {
        if (detailsOut) {
            *detailsOut = tr("No SOCKS5 proxy listening on %1:%2 (%3).")
                              .arg(cleanHost)
                              .arg(port)
                              .arg(probe.errorString());
        }
        return false;
    }

    // Minimal RFC 1928 SOCKS5 greeting: version=5, nmethods=1, method=0x00 (No Auth)
    const QByteArray greeting("\x05\x01\x00", 3);
    if (probe.write(greeting) != greeting.size() || !probe.waitForBytesWritten(timeoutMs)) {
        if (detailsOut) {
            *detailsOut = tr("Connected to %1:%2 but SOCKS5 handshake write failed.").arg(cleanHost).arg(port);
        }
        probe.abort();
        return false;
    }

    if (!probe.waitForReadyRead(timeoutMs)) {
        if (detailsOut) {
            *detailsOut = tr("Connected to %1:%2 but received no SOCKS5 greeting reply.").arg(cleanHost).arg(port);
        }
        probe.abort();
        return false;
    }

    const QByteArray reply = probe.read(2);
    probe.disconnectFromHost();

    if (reply.size() >= 2 && static_cast<unsigned char>(reply[0]) == 0x05) {
        if (detailsOut) {
            *detailsOut = tr("Tor SOCKS5 proxy verified on %1:%2.").arg(cleanHost).arg(port);
        }
        return true;
    }

    if (detailsOut) {
        *detailsOut = tr("Service on %1:%2 is not a valid SOCKS5 proxy.").arg(cleanHost).arg(port);
    }
    return false;
}

void TorChatService::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (!m_enabled) {
        disconnectAndClear();
    }
}

QStringList TorChatService::participants() const
{
    QStringList list(m_participants.begin(), m_participants.end());
    std::sort(list.begin(), list.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return list;
}

void TorChatService::connectToGroupChat(const TorChatConfig& config)
{
    if (!m_enabled) {
        setState(ConnectionState::Error, tr("Anonymous Tor chat is disabled in Settings."));
        return;
    }

    if (!isValidOnionHost(config.onionHost)) {
        setState(ConnectionState::Error,
                 tr("Blocked non-.onion relay address ('%1'). Only Tor v3 .onion hidden services are allowed.")
                     .arg(config.onionHost));
        return;
    }

    disconnectAndClear();
    m_config = config;
    const quint64 gen = ++m_connectGeneration;
    setState(ConnectionState::ProbingTor,
             tr("Checking local Tor SOCKS5 proxy (%1:%2)…").arg(config.socksHost).arg(config.socksPort));

    // Probe Tor SOCKS5 asynchronously so the UI never freezes; automatically check Tor Browser's 9150 fallback
    auto* watcher = new QFutureWatcher<TorProbeOutcome>(this);
    connect(watcher, &QFutureWatcher<TorProbeOutcome>::finished, this, [this, watcher, gen, config]() {
        const TorProbeOutcome res = watcher->result();
        watcher->deleteLater();
        if (gen != m_connectGeneration || !m_enabled) {
            return;
        }
        if (!res.ok) {
            setState(ConnectionState::Error, res.detail);
            emitSystemMessage(res.detail);
            return;
        }
        openTorSocket(config, res.resolvedPort);
    });

    watcher->setFuture(QtConcurrent::run([config]() -> TorProbeOutcome {
        TorProbeOutcome out;
        QString err1;
        if (probeTorSocksProxy(config.socksHost, config.socksPort, 1500, &err1)) {
            out.ok = true;
            out.resolvedPort = config.socksPort;
            out.detail = err1;
            return out;
        }

        // If user configured default loopback Tor daemon port (9050) or Tor Browser port (9150), check the alternate automatically
        if (isLoopbackHost(config.socksHost) && (config.socksPort == 9050 || config.socksPort == 9150)) {
            const quint16 altPort = (config.socksPort == 9050) ? 9150 : 9050;
            QString err2;
            if (probeTorSocksProxy(config.socksHost, altPort, 1500, &err2)) {
                out.ok = true;
                out.resolvedPort = altPort;
                out.detail = err2;
                return out;
            }
            out.detail = tr("Tor SOCKS5 proxy not detected on %1:9050 (Tor service) or %1:9150 (Tor Browser). "
                            "Start Tor or Tor Browser, then click Reconnect.")
                             .arg(config.socksHost);
            return out;
        }

        out.detail = tr("Tor SOCKS5 proxy not reachable on %1:%2. Start Tor and try again.")
                         .arg(config.socksHost)
                         .arg(config.socksPort);
        return out;
    }));
}

void TorChatService::openTorSocket(const TorChatConfig& config, quint16 resolvedSocksPort)
{
    cleanupSocket();

    m_activeSocksPort = resolvedSocksPort;
    m_lastRelayError.clear();
    m_joinSent = false;
    m_nickRetryCount = 0;
    m_receivingNames = false;
    m_participants.clear();
    emitParticipantsSnapshot();

    if (m_nickname.isEmpty()) {
        m_nickname = generateAnonymousNickname();
        emit nicknameChanged(m_nickname);
    }

    // Strict Tor SOCKS5h proxy: DNS/onion resolution is forced remotely through Tor (zero local DNS leak)
    QNetworkProxy torProxy(QNetworkProxy::Socks5Proxy, config.socksHost, resolvedSocksPort);
    torProxy.setCapabilities(QNetworkProxy::TunnelingCapability | QNetworkProxy::HostNameLookupCapability);

    if (config.useTls) {
        auto* sslSock = new QSslSocket(this);
        sslSock->setProxy(torProxy);
        m_socket = sslSock;
        connect(sslSock, &QSslSocket::encrypted, this, &TorChatService::onSocketConnected);
        connect(sslSock, &QSslSocket::readyRead, this, &TorChatService::onSocketReadyRead);
        connect(sslSock, &QSslSocket::disconnected, this, &TorChatService::onSocketDisconnected);
        connect(sslSock, &QAbstractSocket::errorOccurred, this, &TorChatService::onSocketErrorOccurred);

        setState(ConnectionState::Connecting,
                 tr("Connecting via Tor (127.0.0.1:%1) with TLS to .onion relay…").arg(resolvedSocksPort));
        sslSock->connectToHostEncrypted(config.onionHost, config.onionPort);
    } else {
        auto* tcpSock = new QTcpSocket(this);
        tcpSock->setProxy(torProxy);
        m_socket = tcpSock;
        connect(tcpSock, &QTcpSocket::connected, this, &TorChatService::onSocketConnected);
        connect(tcpSock, &QTcpSocket::readyRead, this, &TorChatService::onSocketReadyRead);
        connect(tcpSock, &QTcpSocket::disconnected, this, &TorChatService::onSocketDisconnected);
        connect(tcpSock, &QAbstractSocket::errorOccurred, this, &TorChatService::onSocketErrorOccurred);

        setState(ConnectionState::Connecting,
                 tr("Connecting via Tor SOCKS5h (%1:%2) to .onion hidden service…")
                     .arg(config.socksHost)
                     .arg(resolvedSocksPort));
        tcpSock->connectToHost(config.onionHost, config.onionPort);
    }
}

void TorChatService::connectLoopbackForTest(quint16 loopbackPort, const QString& fixedNickname)
{
    m_enabled = true;
    disconnectAndClear();
    if (!fixedNickname.isEmpty()) {
        m_nickname = fixedNickname;
        emit nicknameChanged(m_nickname);
    }
    m_joinSent = false;
    m_nickRetryCount = 0;

    auto* tcpSock = new QTcpSocket(this);
    tcpSock->setProxy(QNetworkProxy::NoProxy);
    m_socket = tcpSock;

    connect(tcpSock, &QTcpSocket::connected, this, &TorChatService::onSocketConnected);
    connect(tcpSock, &QTcpSocket::readyRead, this, &TorChatService::onSocketReadyRead);
    connect(tcpSock, &QTcpSocket::disconnected, this, &TorChatService::onSocketDisconnected);
    connect(tcpSock, &QAbstractSocket::errorOccurred, this, &TorChatService::onSocketErrorOccurred);

    setState(ConnectionState::Connecting, tr("Connecting to local loopback test relay…"));
    tcpSock->connectToHost(QHostAddress::LocalHost, loopbackPort);
}

void TorChatService::disconnectAndClear()
{
    ++m_connectGeneration;
    m_keepaliveTimer.stop();

    if (m_socket) {
        if (m_socket->state() == QAbstractSocket::ConnectedState) {
            sendRawLine(QStringLiteral("QUIT :MoodBoost anonymous session ended"));
            m_socket->flush();
        }
        cleanupSocket();
    }

    m_readBuffer.clear();
    m_joinSent = false;
    m_receivingNames = false;
    m_participants.clear();
    emitParticipantsSnapshot();
    setState(ConnectionState::Disconnected, tr("Disconnected"));
}

bool TorChatService::sendGroupMessage(const QString& text)
{
    if (!m_socket || m_state != ConnectionState::Joined) {
        return false;
    }

    const QString clean = sanitizeOutgoingText(text);
    if (clean.isEmpty()) {
        return false;
    }

    sendRawLine(QStringLiteral("PRIVMSG %1 :%2").arg(fixedChannel(), clean));

    TorChatMessage selfMsg;
    selfMsg.kind = TorChatMessage::Kind::Self;
    selfMsg.sender = m_nickname;
    selfMsg.content = clean;
    selfMsg.timestampMs = currentUtcMs();
    emit messageReceived(selfMsg);
    return true;
}

QString TorChatService::rotateAnonymousNickname()
{
    const QString nextNick = generateAnonymousNickname();
    if (m_socket && (m_state == ConnectionState::Joined || m_state == ConnectionState::Registering)) {
        sendRawLine(QStringLiteral("NICK %1").arg(nextNick));
        // If not yet joined, update optimistically; when joined, server NICK echo confirms it
        if (m_state == ConnectionState::Registering) {
            m_nickname = nextNick;
            emit nicknameChanged(m_nickname);
        }
    } else {
        m_nickname = nextNick;
        emit nicknameChanged(m_nickname);
    }
    return nextNick;
}

void TorChatService::onSocketConnected()
{
    setState(ConnectionState::Registering,
             tr("Tor circuit established. Registering anonymous alias %1 and auto-joining %2…")
                 .arg(m_nickname, fixedChannel()));
    sendRawLine(QStringLiteral("NICK %1").arg(m_nickname));
    sendRawLine(QStringLiteral("USER mb 0 * :MoodBoost Anonymous"));
    m_keepaliveTimer.start();
}

void TorChatService::onSocketReadyRead()
{
    if (!m_socket) {
        return;
    }
    m_readBuffer.append(m_socket->readAll());

    while (true) {
        const int idx = m_readBuffer.indexOf('\n');
        if (idx < 0) {
            break;
        }
        QByteArray rawLine = m_readBuffer.left(idx);
        m_readBuffer.remove(0, idx + 1);
        if (rawLine.endsWith('\r')) {
            rawLine.chop(1);
        }
        if (!rawLine.isEmpty()) {
            processIrcLine(QString::fromUtf8(rawLine));
        }
    }
}

void TorChatService::onSocketDisconnected()
{
    m_keepaliveTimer.stop();
    m_joinSent = false;
    m_receivingNames = false;
    m_participants.clear();
    emitParticipantsSnapshot();

    if (m_state != ConnectionState::Error && m_state != ConnectionState::Disconnected) {
        setState(ConnectionState::Disconnected, tr("Disconnected from Tor group chat."));
        emitSystemMessage(tr("Disconnected from %1.").arg(fixedChannel()));
    }
}

void TorChatService::onSocketErrorOccurred(QAbstractSocket::SocketError)
{
    if (!m_socket) {
        return;
    }
    const QString err = !m_lastRelayError.isEmpty() ? m_lastRelayError : m_socket->errorString();
    m_keepaliveTimer.stop();
    setState(ConnectionState::Error, tr("Tor connection error: %1").arg(err));
    emitSystemMessage(tr("Tor connection error: %1").arg(err));
}

void TorChatService::onKeepaliveTimeout()
{
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        sendRawLine(QStringLiteral("PING :mb-keepalive"));
    }
}

void TorChatService::setState(ConnectionState newState, const QString& detail)
{
    m_state = newState;
    m_lastStatusDetail = detail;
    emit stateChanged(m_state, detail);
}

void TorChatService::sendRawLine(const QString& line)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    QByteArray payload = line.toUtf8();
    payload.append("\r\n");
    m_socket->write(payload);
}

void TorChatService::processIrcLine(const QString& line)
{
    // RFC 1459/2812 parser: [:prefix] <command> [params...] [:trailing]
    int pos = 0;
    const int len = line.size();

    QString prefix;
    if (pos < len && line.at(pos) == QLatin1Char(':')) {
        const int sp = line.indexOf(QLatin1Char(' '), pos);
        if (sp < 0) {
            return;
        }
        prefix = line.mid(pos + 1, sp - pos - 1);
        pos = sp + 1;
        while (pos < len && line.at(pos) == QLatin1Char(' ')) {
            ++pos;
        }
    }

    QString command;
    {
        const int sp = line.indexOf(QLatin1Char(' '), pos);
        if (sp < 0) {
            command = line.mid(pos).toUpper();
            pos = len;
        } else {
            command = line.mid(pos, sp - pos).toUpper();
            pos = sp + 1;
        }
    }

    QStringList params;
    while (pos < len) {
        while (pos < len && line.at(pos) == QLatin1Char(' ')) {
            ++pos;
        }
        if (pos >= len) {
            break;
        }
        if (line.at(pos) == QLatin1Char(':')) {
            params.append(line.mid(pos + 1));
            break;
        }
        const int sp = line.indexOf(QLatin1Char(' '), pos);
        if (sp < 0) {
            params.append(line.mid(pos));
            break;
        }
        params.append(line.mid(pos, sp - pos));
        pos = sp + 1;
    }

    if (command == QLatin1String("ERROR")) {
        const QString reason = params.isEmpty() ? tr("Relay closed the connection.") : params.last();
        m_lastRelayError = reason;
        emitSystemMessage(tr("Relay error: %1").arg(reason));
        return;
    }

    if (command == QLatin1String("PING")) {
        const QString token = params.isEmpty() ? QStringLiteral("keepalive") : params.last();
        sendRawLine(QStringLiteral("PONG :%1").arg(token));
        return;
    }

    if (command == QLatin1String("001") || command == QLatin1String("376") || command == QLatin1String("422")) {
        if (command == QLatin1String("001") && !params.isEmpty() && !params.first().isEmpty()) {
            if (m_nickname != params.first()) {
                m_nickname = params.first();
                emit nicknameChanged(m_nickname);
            }
        }
        if (!m_joinSent) {
            m_joinSent = true;
            sendRawLine(QStringLiteral("JOIN %1").arg(fixedChannel()));
        }
        return;
    }

    if (command == QLatin1String("433")) {
        // ERR_NICKNAMEINUSE — pick another fresh random anonymous alias automatically
        if (m_nickRetryCount < kMaxNickRetries) {
            ++m_nickRetryCount;
            m_nickname = generateAnonymousNickname();
            emit nicknameChanged(m_nickname);
            sendRawLine(QStringLiteral("NICK %1").arg(m_nickname));
        } else {
            setState(ConnectionState::Error, tr("Could not claim an anonymous nickname after multiple retries."));
        }
        return;
    }

    const QString targetChannel = fixedChannel();

    if (command == QLatin1String("JOIN")) {
        const QString who = extractNickFromPrefix(prefix);
        const QString chan = params.isEmpty() ? QString() : params.first();
        if (chan.compare(targetChannel, Qt::CaseInsensitive) != 0) {
            return;
        }
        if (who.compare(m_nickname, Qt::CaseInsensitive) == 0) {
            m_participants.insert(m_nickname);
            setState(ConnectionState::Joined,
                     tr("Connected anonymously over Tor to %1 as %2").arg(targetChannel, m_nickname));
            emitSystemMessage(tr("Auto-joined fixed group chat %1 anonymously as %2.").arg(targetChannel, m_nickname));
            emitParticipantsSnapshot();
        } else if (!who.isEmpty()) {
            m_participants.insert(who);
            emitParticipantsSnapshot();
            emitSystemMessage(tr("%1 joined %2.").arg(who, targetChannel));
        }
        return;
    }

    if (command == QLatin1String("353") && params.size() >= 4) {
        // RPL_NAMREPLY: <me> <symbol> <channel> :<nicks...>
        if (params[2].compare(targetChannel, Qt::CaseInsensitive) != 0) {
            return;
        }
        if (!m_receivingNames) {
            m_receivingNames = true;
            m_participants.clear();
        }
        const QStringList names = params[3].split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString& rawNick : names) {
            const QString clean = stripNickModePrefixes(rawNick);
            if (!clean.isEmpty()) {
                m_participants.insert(clean);
            }
        }
        return;
    }

    if (command == QLatin1String("366")) {
        // RPL_ENDOFNAMES
        m_receivingNames = false;
        if (!m_nickname.isEmpty()) {
            m_participants.insert(m_nickname);
        }
        emitParticipantsSnapshot();
        return;
    }

    if (command == QLatin1String("PART") && !params.isEmpty()) {
        if (params.first().compare(targetChannel, Qt::CaseInsensitive) != 0) {
            return;
        }
        const QString who = extractNickFromPrefix(prefix);
        if (m_participants.remove(who)) {
            emitParticipantsSnapshot();
            emitSystemMessage(tr("%1 left %2.").arg(who, targetChannel));
        }
        return;
    }

    if (command == QLatin1String("QUIT")) {
        const QString who = extractNickFromPrefix(prefix);
        if (m_participants.remove(who)) {
            emitParticipantsSnapshot();
            emitSystemMessage(tr("%1 disconnected.").arg(who));
        }
        return;
    }

    if (command == QLatin1String("NICK") && !params.isEmpty()) {
        const QString oldNick = extractNickFromPrefix(prefix);
        const QString newNick = params.first();
        if (oldNick.compare(m_nickname, Qt::CaseInsensitive) == 0) {
            m_participants.remove(m_nickname);
            m_nickname = newNick;
            m_participants.insert(m_nickname);
            emit nicknameChanged(m_nickname);
            emitParticipantsSnapshot();
            emitSystemMessage(tr("Your anonymous alias is now %1.").arg(newNick));
        } else if (m_participants.remove(oldNick)) {
            m_participants.insert(newNick);
            emitParticipantsSnapshot();
            emitSystemMessage(tr("%1 is now known as %2.").arg(oldNick, newNick));
        }
        return;
    }

    if (command == QLatin1String("PRIVMSG") && params.size() >= 2) {
        const QString dest = params[0];
        if (dest.compare(targetChannel, Qt::CaseInsensitive) != 0) {
            // Strictly ignore DMs or other channels — fixed group chat only
            return;
        }
        const QString sender = extractNickFromPrefix(prefix);
        QString body = params[1];
        if (body.startsWith(QStringLiteral("\x01""ACTION ")) && body.endsWith(QLatin1Char('\x01'))) {
            body = QStringLiteral("* %1 %2").arg(sender, body.mid(8, body.size() - 9));
        } else if (body.startsWith(QLatin1Char('\x01'))) {
            // Ignore CTCP probes (VERSION, PING, TIME) to protect client privacy/fingerprint!
            return;
        }

        TorChatMessage msg;
        msg.kind = TorChatMessage::Kind::Peer;
        msg.sender = sender.isEmpty() ? tr("Anonymous") : sender;
        msg.content = body;
        msg.timestampMs = currentUtcMs();
        emit messageReceived(msg);
        return;
    }

    if (command == QLatin1String("404") || command == QLatin1String("471")
        || command == QLatin1String("473") || command == QLatin1String("474")
        || command == QLatin1String("475")) {
        const QString reason = params.isEmpty() ? tr("Channel restricted by relay.") : params.last();
        emitSystemMessage(tr("Relay notice: %1").arg(reason));
        return;
    }
}

void TorChatService::emitSystemMessage(const QString& text)
{
    TorChatMessage msg;
    msg.kind = TorChatMessage::Kind::System;
    msg.content = text;
    msg.timestampMs = currentUtcMs();
    emit messageReceived(msg);
}

void TorChatService::emitParticipantsSnapshot()
{
    emit participantsChanged(participants());
}

void TorChatService::cleanupSocket()
{
    if (!m_socket) {
        return;
    }
    m_socket->disconnect(this);
    m_socket->abort();
    m_socket->deleteLater();
    m_socket = nullptr;
}

} // namespace moodboost
