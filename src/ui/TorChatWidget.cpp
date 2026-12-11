// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TorChatWidget.h"

#include "ai/SafetyFilter.h"

#include <QDateTime>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QPainter>
#include <QPen>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace moodboost {

namespace {

constexpr int kMaxTranscriptMessages = 500;

QString formatLocalTime(qint64 utcMs)
{
    if (utcMs <= 0) {
        return QString();
    }
    return QDateTime::fromMSecsSinceEpoch(utcMs).toLocalTime().toString(QStringLiteral("HH:mm"));
}

/// 100% QSS-free QPainter delegate rendering anonymous group chat bubbles using native Qt palette colors.
class TorChatBubbleDelegate final : public QStyledItemDelegate {
public:
    explicit TorChatBubbleDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const auto kind = static_cast<TorChatMessage::Kind>(index.data(TorChatMessageListModel::KindRole).toInt());
        const QString sender = index.data(TorChatMessageListModel::SenderRole).toString();
        const QString text = index.data(TorChatMessageListModel::ContentRole).toString();
        const QString timeStr = formatLocalTime(index.data(TorChatMessageListModel::TimestampRole).toLongLong());

        if (kind == TorChatMessage::Kind::System) {
            QFont sysFont = option.font;
            sysFont.setPointSizeF(qMax(7.5, sysFont.pointSizeF() * 0.90));
            sysFont.setItalic(true);
            painter->setFont(sysFont);
            painter->setPen(option.palette.color(QPalette::PlaceholderText));
            const QString line = timeStr.isEmpty() ? text : QStringLiteral("[%1] %2").arg(timeStr, text);
            painter->drawText(option.rect.adjusted(16, 4, -16, -4), Qt::AlignCenter | Qt::TextWordWrap, line);
            painter->restore();
            return;
        }

        const bool isSelf = (kind == TorChatMessage::Kind::Self);
        const int maxBubbleW = qMax(180, static_cast<int>(option.rect.width() * 0.74));
        const int padX = 12;
        const int padY = 8;

        QFont metaFont = option.font;
        metaFont.setPointSizeF(qMax(7.5, metaFont.pointSizeF() * 0.86));
        metaFont.setWeight(QFont::DemiBold);
        const QFontMetrics metaFm(metaFont);
        const QFontMetrics bodyFm(option.font);

        const QString headerText = timeStr.isEmpty()
                                       ? sender
                                       : QStringLiteral("%1  •  %2").arg(sender, timeStr);
        const int headerW = metaFm.horizontalAdvance(headerText);
        const int headerH = metaFm.height();

        const QRect textBounds = bodyFm.boundingRect(
            QRect(0, 0, maxBubbleW - padX * 2, 10000), Qt::TextWordWrap, text);

        const int innerW = qMax(headerW, textBounds.width());
        const int bubbleW = qMin(maxBubbleW, qMax(110, innerW + padX * 2));
        const int bubbleH = headerH + 4 + textBounds.height() + padY * 2;

        const int x = isSelf ? (option.rect.right() - bubbleW - 12) : (option.rect.left() + 12);
        const int y = option.rect.top() + 5;
        const QRect bubbleRect(x, y, bubbleW, bubbleH);

        const QColor bg = isSelf ? option.palette.highlight().color() : option.palette.base().color();
        const QColor fg = isSelf ? option.palette.highlightedText().color() : option.palette.text().color();
        const QColor metaFg = isSelf ? option.palette.highlightedText().color()
                                     : option.palette.color(QPalette::Link);
        const QColor border = isSelf ? bg.darker(110) : option.palette.mid().color();

        painter->setBrush(bg);
        painter->setPen(QPen(border, 1));
        painter->drawRoundedRect(bubbleRect, 8, 8);

        painter->setFont(metaFont);
        painter->setPen(metaFg);
        painter->drawText(
            QRect(bubbleRect.left() + padX, bubbleRect.top() + padY, bubbleW - padX * 2, headerH),
            Qt::AlignLeft | Qt::AlignVCenter,
            headerText);

        painter->setFont(option.font);
        painter->setPen(fg);
        painter->drawText(
            QRect(bubbleRect.left() + padX,
                  bubbleRect.top() + padY + headerH + 4,
                  bubbleW - padX * 2,
                  textBounds.height() + 4),
            Qt::TextWordWrap,
            text);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int viewW = option.rect.width() > 0 ? option.rect.width() : 520;
        const auto kind = static_cast<TorChatMessage::Kind>(index.data(TorChatMessageListModel::KindRole).toInt());
        const QString text = index.data(TorChatMessageListModel::ContentRole).toString();

        if (kind == TorChatMessage::Kind::System) {
            QFont sysFont = option.font;
            sysFont.setPointSizeF(qMax(7.5, sysFont.pointSizeF() * 0.90));
            const QFontMetrics fm(sysFont);
            const QRect b = fm.boundingRect(QRect(0, 0, qMax(160, viewW - 32), 10000), Qt::TextWordWrap, text);
            return QSize(viewW, b.height() + 12);
        }

        const int maxBubbleW = qMax(180, static_cast<int>(viewW * 0.74));
        QFont metaFont = option.font;
        metaFont.setPointSizeF(qMax(7.5, metaFont.pointSizeF() * 0.86));
        const int headerH = QFontMetrics(metaFont).height();
        const QFontMetrics bodyFm(option.font);
        const QRect textBounds = bodyFm.boundingRect(QRect(0, 0, maxBubbleW - 24, 10000), Qt::TextWordWrap, text);
        return QSize(viewW, headerH + 4 + textBounds.height() + 28);
    }
};

} // namespace

TorChatMessageListModel::TorChatMessageListModel(QObject* parent)
    : QAbstractListModel(parent) {}

void TorChatMessageListModel::appendMessage(const TorChatMessage& msg)
{
    if (m_messages.size() >= kMaxTranscriptMessages) {
        beginRemoveRows(QModelIndex(), 0, 0);
        m_messages.removeFirst();
        endRemoveRows();
    }
    const int row = m_messages.size();
    beginInsertRows(QModelIndex(), row, row);
    m_messages.append(msg);
    endInsertRows();
}

void TorChatMessageListModel::clear()
{
    beginResetModel();
    m_messages.clear();
    endResetModel();
}

int TorChatMessageListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_messages.size();
}

QVariant TorChatMessageListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size()) {
        return {};
    }
    const TorChatMessage& msg = m_messages[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case ContentRole:
        return msg.content;
    case KindRole:
        return static_cast<int>(msg.kind);
    case SenderRole:
        return msg.sender;
    case TimestampRole:
        return msg.timestampMs;
    default:
        return {};
    }
}

TorChatWidget::TorChatWidget(SettingsRepository* settingsRepo,
                             TorChatService* torChatService,
                             TorDaemonManager* torDaemonManager,
                             QWidget* parent)
    : QWidget(parent)
    , m_settingsRepo(settingsRepo)
    , m_torChatService(torChatService)
    , m_torDaemonManager(torDaemonManager)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 20, 24, 20);
    root->setSpacing(12);

    // Header
    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(3);
    auto* pageTitle = new QLabel(tr("Anonymous Group Chat (Tor)"), this);
    pageTitle->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(pageTitle);

    auto* pageSub = new QLabel(
        tr("Fixed community room %1 — auto-joined anonymously over Tor (.onion) with zero clearnet fallback.")
            .arg(TorChatService::fixedChannel()),
        this);
    pageSub->setProperty("role", QStringLiteral("muted"));
    pageSub->setWordWrap(true);
    headerCol->addWidget(pageSub);
    root->addLayout(headerCol);

    // Permanent privacy & community safety banner
    auto* infoBanner = new QFrame(this);
    infoBanner->setObjectName(QStringLiteral("BannerInfo"));
    auto* ibLayout = new QHBoxLayout(infoBanner);
    ibLayout->setContentsMargins(14, 8, 14, 8);
    auto* ibLbl = new QLabel(
        tr("Anonymous peer chat over Tor — never share personal details. Messages stay in RAM only and clear when you disconnect or lock your vault."),
        infoBanner);
    ibLbl->setWordWrap(true);
    ibLayout->addWidget(ibLbl);
    root->addWidget(infoBanner);

    // Crisis Support Banner (triggered locally via SafetyFilter)
    m_crisisSupportCard = new QFrame(this);
    m_crisisSupportCard->setObjectName(QStringLiteral("BannerSupport"));
    m_crisisSupportCard->hide();
    auto* csLayout = new QHBoxLayout(m_crisisSupportCard);
    csLayout->setContentsMargins(14, 10, 14, 10);
    csLayout->setSpacing(12);
    auto* csLbl = new QLabel(
        tr("If you are in distress or crisis, peer group chat is not an emergency service. Real human crisis support is available right now."),
        m_crisisSupportCard);
    csLbl->setWordWrap(true);
    csLayout->addWidget(csLbl, 1);
    auto* csBtn = new QPushButton(tr("Support Resources"), m_crisisSupportCard);
    csBtn->setProperty("primary", true);
    csBtn->setCursor(Qt::PointingHandCursor);
    csLayout->addWidget(csBtn);
    root->addWidget(m_crisisSupportCard);
    connect(csBtn, &QPushButton::clicked, this, &TorChatWidget::supportResourcesRequested);

    // Tor Error / Proxy Missing Banner with 1-Click Setup & Start Tor
    m_torErrorBanner = new QFrame(this);
    m_torErrorBanner->setObjectName(QStringLiteral("BannerWarning"));
    m_torErrorBanner->hide();
    auto* errLayout = new QHBoxLayout(m_torErrorBanner);
    errLayout->setContentsMargins(14, 10, 14, 10);
    errLayout->setSpacing(10);
    m_torErrorLabel = new QLabel(m_torErrorBanner);
    m_torErrorLabel->setWordWrap(true);
    errLayout->addWidget(m_torErrorLabel, 1);

    m_oneClickTorBtn = new QPushButton(tr("1-Click Setup & Start Tor"), m_torErrorBanner);
    m_oneClickTorBtn->setProperty("primary", true);
    m_oneClickTorBtn->setCursor(Qt::PointingHandCursor);
    m_oneClickTorBtn->setAccessibleName(tr("Automatically install and start official Tor"));
    connect(m_oneClickTorBtn, &QPushButton::clicked, this, &TorChatWidget::onOneClickTorSetupClicked);
    errLayout->addWidget(m_oneClickTorBtn);

    auto* settingsErrBtn = new QPushButton(tr("Tor Settings"), m_torErrorBanner);
    settingsErrBtn->setCursor(Qt::PointingHandCursor);
    connect(settingsErrBtn, &QPushButton::clicked, this, &TorChatWidget::openTorSettingsRequested);
    errLayout->addWidget(settingsErrBtn);
    root->addWidget(m_torErrorBanner);

    // 1-Click Tor Download / Bootstrap Progress Banner
    m_torProgressBanner = new QFrame(this);
    m_torProgressBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_torProgressBanner->hide();
    auto* progV = new QVBoxLayout(m_torProgressBanner);
    progV->setContentsMargins(14, 10, 14, 10);
    progV->setSpacing(6);
    auto* progTop = new QHBoxLayout();
    m_torProgressLabel = new QLabel(tr("Setting up Tor…"), m_torProgressBanner);
    m_torProgressLabel->setWordWrap(true);
    progTop->addWidget(m_torProgressLabel, 1);
    m_cancelTorSetupBtn = new QPushButton(tr("Cancel"), m_torProgressBanner);
    m_cancelTorSetupBtn->setCursor(Qt::PointingHandCursor);
    connect(m_cancelTorSetupBtn, &QPushButton::clicked, this, [this]() {
        m_connectAfterTorReady = false;
        if (m_torDaemonManager) {
            m_torDaemonManager->cancelSetup();
        }
    });
    progTop->addWidget(m_cancelTorSetupBtn);
    progV->addLayout(progTop);
    m_torProgressBar = new QProgressBar(m_torProgressBanner);
    m_torProgressBar->setRange(0, 100);
    m_torProgressBar->setValue(0);
    m_torProgressBar->setMaximumHeight(12);
    progV->addWidget(m_torProgressBar);
    root->addWidget(m_torProgressBanner);

    // Connection & Alias Control Bar
    auto* ctrlCard = new QFrame(this);
    ctrlCard->setProperty("card", true);
    auto* ctrlLayout = new QHBoxLayout(ctrlCard);
    ctrlLayout->setContentsMargins(14, 10, 14, 10);
    ctrlLayout->setSpacing(10);

    m_statusLabel = new QLabel(tr("Status: Disconnected"), ctrlCard);
    m_statusLabel->setProperty("role", QStringLiteral("sectionLabel"));
    ctrlLayout->addWidget(m_statusLabel, 1);

    const QString initialAlias = m_torChatService ? m_torChatService->currentNickname() : tr("Anonymous");
    m_aliasLabel = new QLabel(tr("Alias: %1").arg(initialAlias), ctrlCard);
    m_aliasLabel->setProperty("role", QStringLiteral("muted"));
    ctrlLayout->addWidget(m_aliasLabel);

    m_newAliasBtn = new QPushButton(tr("New Alias"), ctrlCard);
    m_newAliasBtn->setCursor(Qt::PointingHandCursor);
    m_newAliasBtn->setAccessibleName(tr("Generate a new random anonymous alias"));
    ctrlLayout->addWidget(m_newAliasBtn);

    m_connectBtn = new QPushButton(tr("Connect via Tor"), ctrlCard);
    m_connectBtn->setProperty("primary", true);
    m_connectBtn->setCursor(Qt::PointingHandCursor);
    m_connectBtn->setAccessibleName(tr("Connect or disconnect Tor anonymous group chat"));
    ctrlLayout->addWidget(m_connectBtn);

    auto* clearBtn = new QPushButton(tr("Clear"), ctrlCard);
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->setAccessibleName(tr("Clear in-memory chat messages"));
    ctrlLayout->addWidget(clearBtn);

    auto* torSettingsBtn = new QPushButton(tr("Settings"), ctrlCard);
    torSettingsBtn->setCursor(Qt::PointingHandCursor);
    torSettingsBtn->setAccessibleName(tr("Open Tor chat settings"));
    ctrlLayout->addWidget(torSettingsBtn);

    root->addWidget(ctrlCard);

    // Main Horizontal Splitter: Left = Fixed Group Chat Room, Right = Online Anonymous Peers
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    auto* chatCard = new QFrame(splitter);
    chatCard->setProperty("card", true);
    auto* chatLayout = new QVBoxLayout(chatCard);
    chatLayout->setContentsMargins(14, 14, 14, 14);
    chatLayout->setSpacing(10);

    m_messageModel = new TorChatMessageListModel(this);
    m_chatView = new QListView(chatCard);
    m_chatView->setModel(m_messageModel);
    m_chatView->setItemDelegate(new TorChatBubbleDelegate(m_chatView));
    m_chatView->setResizeMode(QListView::Adjust);
    m_chatView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_chatView->setSelectionMode(QAbstractItemView::NoSelection);
    m_chatView->setAccessibleName(tr("Anonymous Tor group chat messages"));
    chatLayout->addWidget(m_chatView, 1);

    auto* inputRow = new QHBoxLayout();
    inputRow->setSpacing(8);
    m_inputEdit = new QLineEdit(chatCard);
    m_inputEdit->setMinimumHeight(32);
    m_inputEdit->setPlaceholderText(
        tr("Message %1 anonymously over Tor…").arg(TorChatService::fixedChannel()));
    m_inputEdit->setEnabled(false);
    m_inputEdit->setAccessibleName(tr("Anonymous group message input"));
    inputRow->addWidget(m_inputEdit, 1);

    m_sendBtn = new QPushButton(tr("Send"), chatCard);
    m_sendBtn->setProperty("primary", true);
    m_sendBtn->setMinimumSize(84, 32);
    m_sendBtn->setEnabled(false);
    m_sendBtn->setCursor(Qt::PointingHandCursor);
    m_sendBtn->setAccessibleName(tr("Send anonymous group message"));
    inputRow->addWidget(m_sendBtn);
    chatLayout->addLayout(inputRow);

    auto* peersCard = new QFrame(splitter);
    peersCard->setProperty("card", true);
    peersCard->setMinimumWidth(185);
    peersCard->setMaximumWidth(260);
    auto* peersLayout = new QVBoxLayout(peersCard);
    peersLayout->setContentsMargins(12, 12, 12, 12);
    peersLayout->setSpacing(8);

    m_peersHeaderLabel = new QLabel(tr("Online in Room (0)"), peersCard);
    m_peersHeaderLabel->setProperty("role", QStringLiteral("sectionLabel"));
    peersLayout->addWidget(m_peersHeaderLabel);

    m_peersList = new QListWidget(peersCard);
    m_peersList->setAccessibleName(tr("Online anonymous group participants"));
    peersLayout->addWidget(m_peersList, 1);

    splitter->addWidget(chatCard);
    splitter->addWidget(peersCard);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // UI signal wiring
    connect(m_connectBtn, &QPushButton::clicked, this, &TorChatWidget::onConnectToggleClicked);
    connect(m_newAliasBtn, &QPushButton::clicked, this, &TorChatWidget::onRotateAliasClicked);
    connect(m_sendBtn, &QPushButton::clicked, this, &TorChatWidget::onSendClicked);
    connect(m_inputEdit, &QLineEdit::returnPressed, this, &TorChatWidget::onSendClicked);
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        m_messageModel->clear();
        m_crisisSupportCard->hide();
    });
    connect(torSettingsBtn, &QPushButton::clicked, this, &TorChatWidget::openTorSettingsRequested);

    if (m_torChatService) {
        connect(m_torChatService, &TorChatService::stateChanged,
                this, &TorChatWidget::onServiceStateChanged);
        connect(m_torChatService, &TorChatService::nicknameChanged, this, [this](const QString& nick) {
            m_aliasLabel->setText(tr("Alias: %1").arg(nick));
            if (m_torChatService) {
                onParticipantsChanged(m_torChatService->participants());
            }
        });
        connect(m_torChatService, &TorChatService::messageReceived, this, [this](const TorChatMessage& msg) {
            m_messageModel->appendMessage(msg);
            m_chatView->scrollToBottom();
        });
        connect(m_torChatService, &TorChatService::participantsChanged,
                this, &TorChatWidget::onParticipantsChanged);
    }

    if (m_torDaemonManager) {
        connect(m_torDaemonManager, &TorDaemonManager::stateChanged,
                this, &TorChatWidget::onTorDaemonStateChanged);
        connect(m_torDaemonManager, &TorDaemonManager::progressChanged, this,
                [this](int pct, const QString& detail) {
                    m_torProgressBar->setValue(pct);
                    m_torProgressLabel->setText(detail);
                });
        connect(m_torDaemonManager, &TorDaemonManager::torReady, this,
                [this](const QString&, quint16 activePort) {
                    if (m_settingsRepo && m_settingsRepo->torSocksPort() != activePort) {
                        m_settingsRepo->setTorSocksPort(activePort);
                    }
                    m_torProgressBanner->hide();
                    if (m_connectAfterTorReady) {
                        m_connectAfterTorReady = false;
                        connectUsingSettings();
                    }
                });
        connect(m_torDaemonManager, &TorDaemonManager::setupFailed, this,
                [this](const QString& err) {
                    m_connectAfterTorReady = false;
                    m_torProgressBanner->hide();
                    m_torErrorLabel->setText(err);
                    m_torErrorBanner->show();
                });
    }
}

void TorChatWidget::onViewActivated()
{
    if (!m_torChatService || !m_settingsRepo || !m_settingsRepo->torChatEnabled()) {
        return;
    }
    if (m_torDaemonManager && m_torDaemonManager->isBusy()) {
        return;
    }
    // Auto-connect & auto-join the fixed group chat when user enters the view while disconnected.
    // If built-in Tor is already installed locally but not running yet, start it automatically!
    if (m_torChatService->state() == TorChatService::ConnectionState::Disconnected) {
        if (m_torDaemonManager && m_torDaemonManager->isTorInstalled() && !m_torDaemonManager->isRunning()) {
            onOneClickTorSetupClicked();
        } else {
            connectUsingSettings();
        }
    }
}

void TorChatWidget::clearForLock()
{
    m_connectAfterTorReady = false;
    if (m_torChatService) {
        m_torChatService->disconnectAndClear();
    }
    m_messageModel->clear();
    m_peersList->clear();
    m_peersHeaderLabel->setText(tr("Online in Room (0)"));
    m_inputEdit->clear();
    m_crisisSupportCard->hide();
    m_torErrorBanner->hide();
    m_torProgressBanner->hide();
}

void TorChatWidget::connectUsingSettings()
{
    if (!m_torChatService || !m_settingsRepo) {
        return;
    }
    TorChatConfig cfg;
    cfg.socksHost = m_settingsRepo->torSocksHost();
    cfg.socksPort = static_cast<quint16>(m_settingsRepo->torSocksPort());
    cfg.onionHost = m_settingsRepo->torOnionHost();
    cfg.onionPort = static_cast<quint16>(m_settingsRepo->torOnionPort());
    cfg.useTls = m_settingsRepo->torOnionUseTls();

    m_torChatService->setEnabled(m_settingsRepo->torChatEnabled());
    m_torChatService->connectToGroupChat(cfg);
}

void TorChatWidget::onConnectToggleClicked()
{
    if (!m_torChatService) {
        return;
    }
    const auto st = m_torChatService->state();
    if (st == TorChatService::ConnectionState::Disconnected || st == TorChatService::ConnectionState::Error) {
        if (m_torDaemonManager && m_torDaemonManager->isTorInstalled() && !m_torDaemonManager->isRunning()) {
            onOneClickTorSetupClicked();
        } else {
            connectUsingSettings();
        }
    } else {
        m_connectAfterTorReady = false;
        m_torChatService->disconnectAndClear();
    }
}

void TorChatWidget::onOneClickTorSetupClicked()
{
    if (!m_torDaemonManager) {
        return;
    }
    m_connectAfterTorReady = true;
    m_torErrorBanner->hide();
    m_torProgressBanner->show();
    const QString host = m_settingsRepo ? m_settingsRepo->torSocksHost() : QStringLiteral("127.0.0.1");
    const quint16 port = m_settingsRepo ? static_cast<quint16>(m_settingsRepo->torSocksPort()) : 9050;
    m_torDaemonManager->setupAndStartOneClick(host, port);
}

void TorChatWidget::onTorDaemonStateChanged(TorDaemonManager::State state, const QString& detail)
{
    if (state == TorDaemonManager::State::ResolvingRelease
        || state == TorDaemonManager::State::Downloading
        || state == TorDaemonManager::State::Verifying
        || state == TorDaemonManager::State::Extracting
        || state == TorDaemonManager::State::Bootstrapping) {
        m_torErrorBanner->hide();
        m_torProgressBanner->show();
        m_torProgressLabel->setText(detail);
        if (state == TorDaemonManager::State::ResolvingRelease
            || state == TorDaemonManager::State::Verifying
            || state == TorDaemonManager::State::Extracting) {
            m_torProgressBar->setRange(0, 0);
        } else {
            m_torProgressBar->setRange(0, 100);
            m_torProgressBar->setValue(m_torDaemonManager ? m_torDaemonManager->progressPercent() : 0);
        }
        m_statusLabel->setText(detail);
    } else if (state == TorDaemonManager::State::Running) {
        m_torProgressBanner->hide();
    } else if (state == TorDaemonManager::State::Stopped) {
        m_torProgressBanner->hide();
    }
    if (m_oneClickTorBtn && m_torDaemonManager) {
        m_oneClickTorBtn->setText(m_torDaemonManager->isTorInstalled()
                                      ? tr("1-Click Start Built-in Tor")
                                      : tr("1-Click Setup & Start Tor"));
    }
}

void TorChatWidget::onRotateAliasClicked()
{
    if (!m_torChatService) {
        return;
    }
    const QString nick = m_torChatService->rotateAnonymousNickname();
    m_aliasLabel->setText(tr("Alias: %1").arg(nick));
}

void TorChatWidget::onSendClicked()
{
    if (!m_torChatService || !m_torChatService->isJoined()) {
        return;
    }
    const QString text = m_inputEdit->text().trimmed();
    if (text.isEmpty()) {
        return;
    }
    m_inputEdit->clear();

    // Local crisis detection (never leaves device)
    static const SafetyFilter safetyFilter;
    if (safetyFilter.detectCrisis(text)) {
        m_crisisSupportCard->show();
    }

    m_torChatService->sendGroupMessage(text);
    m_chatView->scrollToBottom();
}

void TorChatWidget::onServiceStateChanged(TorChatService::ConnectionState state, const QString& detail)
{
    updateControlsForState(state, detail);
}

void TorChatWidget::onParticipantsChanged(const QStringList& participants)
{
    m_peersList->clear();
    const QString selfNick = m_torChatService ? m_torChatService->currentNickname() : QString();
    for (const QString& nick : participants) {
        if (!selfNick.isEmpty() && nick.compare(selfNick, Qt::CaseInsensitive) == 0) {
            m_peersList->addItem(tr("%1 (you)").arg(nick));
        } else {
            m_peersList->addItem(nick);
        }
    }
    m_peersHeaderLabel->setText(tr("Online in Room (%1)").arg(participants.size()));
}

void TorChatWidget::updateControlsForState(TorChatService::ConnectionState state, const QString& detail)
{
    const bool joined = (state == TorChatService::ConnectionState::Joined);
    const bool busy = (state == TorChatService::ConnectionState::ProbingTor
                       || state == TorChatService::ConnectionState::Connecting
                       || state == TorChatService::ConnectionState::Registering);

    m_inputEdit->setEnabled(joined);
    m_sendBtn->setEnabled(joined);

    if (joined) {
        m_torErrorBanner->hide();
        m_statusLabel->setText(tr("Connected via Tor (SOCKS5 :%1) • %2")
                                   .arg(m_torChatService ? m_torChatService->activeSocksPort() : 9050)
                                   .arg(TorChatService::fixedChannel()));
        m_connectBtn->setText(tr("Disconnect"));
        m_connectBtn->setProperty("primary", false);
        m_connectBtn->setProperty("danger", true);
        m_inputEdit->setFocus();
    } else if (busy) {
        m_torErrorBanner->hide();
        m_statusLabel->setText(detail.isEmpty() ? tr("Connecting via Tor…") : detail);
        m_connectBtn->setText(tr("Cancel"));
        m_connectBtn->setProperty("primary", false);
        m_connectBtn->setProperty("danger", false);
    } else if (state == TorChatService::ConnectionState::Error) {
        m_statusLabel->setText(tr("Tor connection unavailable"));
        m_torErrorLabel->setText(detail);
        m_torErrorBanner->show();
        m_connectBtn->setText(tr("Reconnect"));
        m_connectBtn->setProperty("primary", true);
        m_connectBtn->setProperty("danger", false);
    } else {
        m_torErrorBanner->hide();
        m_statusLabel->setText(tr("Disconnected"));
        m_connectBtn->setText(tr("Connect via Tor"));
        m_connectBtn->setProperty("primary", true);
        m_connectBtn->setProperty("danger", false);
    }

    if (m_connectBtn->style()) {
        m_connectBtn->style()->polish(m_connectBtn);
    }
    m_connectBtn->update();
}

} // namespace moodboost
