// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CompanionWidget.h"

#include "ai/SafetyFilter.h"

#include <QFont>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace moodboost {

namespace {

class ChatBubbleDelegate : public QStyledItemDelegate {
public:
    explicit ChatBubbleDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QString role = index.data(ChatBubbleListModel::RoleNameRole).toString();
        const QString text = index.data(ChatBubbleListModel::ContentRole).toString();
        const bool isUser = (role == QStringLiteral("user"));

        const int maxBubbleW = qMax(180, static_cast<int>(option.rect.width() * 0.72));
        const int padX = 14;
        const int padY = 10;

        const QFontMetrics fm(option.font);
        const QString displayText = text.isEmpty() ? QObject::tr("…") : text;
        const QRect textBounds = fm.boundingRect(QRect(0, 0, maxBubbleW - padX * 2, 10000), Qt::TextWordWrap, displayText);
        const int bubbleW = qMin(maxBubbleW, qMax(80, textBounds.width() + padX * 2));
        const int bubbleH = textBounds.height() + padY * 2;

        const int x = isUser ? (option.rect.right() - bubbleW - 12) : (option.rect.left() + 12);
        const int y = option.rect.top() + 6;
        const QRect bubbleRect(x, y, bubbleW, bubbleH);

        QColor bg = isUser ? option.palette.highlight().color() : option.palette.base().color();
        QColor fg = isUser ? option.palette.highlightedText().color() : option.palette.text().color();
        QColor border = isUser ? bg : option.palette.mid().color();

        painter->setBrush(bg);
        painter->setPen(QPen(border, 1));
        painter->drawRoundedRect(bubbleRect, 12, 12);

        painter->setFont(option.font);
        painter->setPen(fg);
        painter->drawText(bubbleRect.adjusted(padX, padY, -padX, -padY), Qt::TextWordWrap, displayText);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int viewW = option.rect.width() > 0 ? option.rect.width() : 520;
        const int maxBubbleW = qMax(180, static_cast<int>(viewW * 0.72));
        const QString text = index.data(ChatBubbleListModel::ContentRole).toString();
        const QString displayText = text.isEmpty() ? QObject::tr("…") : text;

        const QFontMetrics fm(option.font);
        const QRect textBounds = fm.boundingRect(QRect(0, 0, maxBubbleW - 28, 10000), Qt::TextWordWrap, displayText);
        return QSize(viewW, textBounds.height() + 32);
    }
};

} // namespace

ChatBubbleListModel::ChatBubbleListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

void ChatBubbleListModel::setMessages(const QVector<AIMessage>& messages)
{
    beginResetModel();
    m_messages = messages;
    endResetModel();
}

void ChatBubbleListModel::appendMessage(const AIMessage& msg)
{
    const int row = m_messages.size();
    beginInsertRows(QModelIndex(), row, row);
    m_messages.append(msg);
    endInsertRows();
}

void ChatBubbleListModel::updateLastAssistantContent(const QString& content)
{
    if (m_messages.isEmpty()) {
        return;
    }
    AIMessage& last = m_messages.last();
    if (last.role != QStringLiteral("assistant")) {
        return;
    }
    last.content = content;
    const QModelIndex idx = index(m_messages.size() - 1);
    emit dataChanged(idx, idx, {Qt::DisplayRole, ContentRole});
}

void ChatBubbleListModel::clear()
{
    beginResetModel();
    m_messages.clear();
    endResetModel();
}

int ChatBubbleListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_messages.size();
}

QVariant ChatBubbleListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size()) {
        return {};
    }
    const AIMessage& msg = m_messages[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case ContentRole:
        return msg.content;
    case RoleNameRole:
        return msg.role;
    case TimestampRole:
        return msg.createdAt;
    default:
        return {};
    }
}

CompanionWidget::CompanionWidget(AIChatRepository* chatRepo,
                                 MoodRepository* moodRepo,
                                 SettingsRepository* settingsRepo,
                                 ModelManager* modelManager,
                                 AIService* aiService,
                                 QWidget* parent)
    : QWidget(parent)
    , m_chatRepo(chatRepo)
    , m_moodRepo(moodRepo)
    , m_settingsRepo(settingsRepo)
    , m_modelManager(modelManager)
    , m_aiService(aiService)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* pageTitle = new QLabel(tr("AI Companion"), this);
    pageTitle->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(pageTitle);

    auto* pageSub = new QLabel(tr("100% local, offline companion powered by open SmolLM weights on your computer."), this);
    pageSub->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(pageSub);
    root->addLayout(headerCol);

    // Permanent AI disclaimer banner (§4.12)
    auto* topBanner = new QFrame(this);
    topBanner->setObjectName(QStringLiteral("BannerInfo"));
    auto* tbLayout = new QHBoxLayout(topBanner);
    tbLayout->setContentsMargins(16, 10, 16, 10);
    auto* tbLbl = new QLabel(tr("Private on-device AI companion. Not a therapist or emergency service."), topBanner);
    tbLbl->setProperty("role", QStringLiteral("sectionLabel"));
    tbLbl->setWordWrap(true);
    tbLayout->addWidget(tbLbl);
    root->addWidget(topBanner);

    // Crisis Support Card (shown immediately above chat when SafetyFilter triggers)
    m_crisisSupportCard = new QFrame(this);
    m_crisisSupportCard->setObjectName(QStringLiteral("BannerSupport"));
    m_crisisSupportCard->hide();
    auto* csLayout = new QHBoxLayout(m_crisisSupportCard);
    csLayout->setContentsMargins(16, 12, 16, 12);
    csLayout->setSpacing(12);
    auto* csLbl = new QLabel(
        tr("It sounds like you may be going through a very difficult time. You deserve real human support right now."),
        m_crisisSupportCard);
    csLbl->setWordWrap(true);
    csLayout->addWidget(csLbl, 1);
    auto* csBtn = new QPushButton(tr("Support Resources"), m_crisisSupportCard);
    csBtn->setProperty("primary", true);
    csBtn->setCursor(Qt::PointingHandCursor);
    csBtn->setAccessibleName(tr("Open crisis support resources"));
    csLayout->addWidget(csBtn);
    root->addWidget(m_crisisSupportCard);
    connect(csBtn, &QPushButton::clicked, this, &CompanionWidget::supportResourcesRequested);

    // Model Missing Banner
    m_modelMissingBanner = new QFrame(this);
    m_modelMissingBanner->setObjectName(QStringLiteral("BannerWarning"));
    m_modelMissingBanner->hide();
    auto* mmLayout = new QHBoxLayout(m_modelMissingBanner);
    mmLayout->setContentsMargins(16, 12, 16, 12);
    mmLayout->setSpacing(12);
    auto* mmLbl = new QLabel(
        tr("No local AI model is installed for your selected profile. Download a model or import a verified .gguf file in Settings."),
        m_modelMissingBanner);
    mmLbl->setWordWrap(true);
    mmLayout->addWidget(mmLbl, 1);
    auto* mmBtn = new QPushButton(tr("Open AI Settings"), m_modelMissingBanner);
    mmBtn->setCursor(Qt::PointingHandCursor);
    mmBtn->setAccessibleName(tr("Open AI settings"));
    mmLayout->addWidget(mmBtn);
    root->addWidget(m_modelMissingBanner);
    connect(mmBtn, &QPushButton::clicked, this, &CompanionWidget::openAiSettingsRequested);

    // Main Splitter
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // Left: Conversations Card
    auto* leftCard = new QFrame(splitter);
    leftCard->setProperty("card", true);
    auto* leftLayout = new QVBoxLayout(leftCard);
    leftLayout->setContentsMargins(16, 16, 16, 16);
    leftLayout->setSpacing(10);

    auto* convBtnRow = new QHBoxLayout();
    convBtnRow->setSpacing(8);
    auto* newBtn = new QPushButton(tr("New"), leftCard);
    newBtn->setProperty("primary", true);
    newBtn->setCursor(Qt::PointingHandCursor);
    newBtn->setAccessibleName(tr("New companion conversation"));
    auto* renameBtn = new QPushButton(tr("Rename"), leftCard);
    renameBtn->setCursor(Qt::PointingHandCursor);
    renameBtn->setAccessibleName(tr("Rename conversation"));
    auto* delBtn = new QPushButton(tr("Delete"), leftCard);
    delBtn->setCursor(Qt::PointingHandCursor);
    delBtn->setAccessibleName(tr("Delete conversation"));
    convBtnRow->addWidget(newBtn);
    convBtnRow->addWidget(renameBtn);
    convBtnRow->addWidget(delBtn);
    leftLayout->addLayout(convBtnRow);

    m_convList = new QListWidget(leftCard);
    m_convList->setProperty("embedded", true);
    m_convList->setAccessibleName(tr("Companion conversations"));
    leftLayout->addWidget(m_convList, 1);

    // Right: Chat view + composer Card
    auto* rightCard = new QFrame(splitter);
    rightCard->setProperty("card", true);
    auto* rightLayout = new QVBoxLayout(rightCard);
    rightLayout->setContentsMargins(16, 16, 16, 16);
    rightLayout->setSpacing(10);

    m_bubbleModel = new ChatBubbleListModel(this);
    m_chatView = new QListView(rightCard);
    m_chatView->setProperty("embedded", true);
    m_chatView->setModel(m_bubbleModel);
    m_chatView->setItemDelegate(new ChatBubbleDelegate(m_chatView));
    m_chatView->setResizeMode(QListView::Adjust);
    m_chatView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_chatView->setSelectionMode(QAbstractItemView::NoSelection);
    m_chatView->setAccessibleName(tr("Companion chat messages"));
    rightLayout->addWidget(m_chatView, 1);

    auto* inputRow = new QHBoxLayout();
    inputRow->setSpacing(10);
    m_inputEdit = new QLineEdit(rightCard);
    m_inputEdit->setPlaceholderText(tr("Write a message to your private offline companion..."));
    m_inputEdit->setAccessibleName(tr("Message input"));
    inputRow->addWidget(m_inputEdit, 1);

    m_sendBtn = new QPushButton(tr("Send"), rightCard);
    m_sendBtn->setProperty("primary", true);
    m_sendBtn->setCursor(Qt::PointingHandCursor);
    m_sendBtn->setAccessibleName(tr("Send message"));
    inputRow->addWidget(m_sendBtn);

    m_stopBtn = new QPushButton(tr("Stop"), rightCard);
    m_stopBtn->setProperty("danger", true);
    m_stopBtn->setCursor(Qt::PointingHandCursor);
    m_stopBtn->setEnabled(false);
    m_stopBtn->setAccessibleName(tr("Stop AI generation"));
    inputRow->addWidget(m_stopBtn);
    rightLayout->addLayout(inputRow);

    splitter->addWidget(leftCard);
    splitter->addWidget(rightCard);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    root->addWidget(splitter, 1);

    connect(newBtn, &QPushButton::clicked, this, &CompanionWidget::onNewConversation);
    connect(renameBtn, &QPushButton::clicked, this, &CompanionWidget::onRenameConversation);
    connect(delBtn, &QPushButton::clicked, this, &CompanionWidget::onDeleteConversation);
    connect(m_convList, &QListWidget::currentRowChanged, this, &CompanionWidget::onConversationSelected);
    connect(m_sendBtn, &QPushButton::clicked, this, &CompanionWidget::onSendClicked);
    connect(m_inputEdit, &QLineEdit::returnPressed, this, &CompanionWidget::onSendClicked);
    connect(m_stopBtn, &QPushButton::clicked, this, &CompanionWidget::onStopClicked);

    if (m_aiService) {
        connect(m_aiService, &AIService::tokenReceived, this,
                [this](quint64 reqId, const QString& visibleTextSoFar) {
                    if (reqId != m_activeReqId) {
                        return;
                    }
                    m_bubbleModel->updateLastAssistantContent(visibleTextSoFar);
                    m_chatView->scrollToBottom();
                });

        connect(m_aiService, &AIService::chatFinished, this,
                [this](quint64 reqId, const QString& finalReply, bool crisisDetected, bool) {
                    if (reqId != m_activeReqId) {
                        return;
                    }
                    m_activeReqId = 0;
                    m_bubbleModel->updateLastAssistantContent(finalReply);

                    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
                    if (saveHistory && m_chatRepo && m_activeConvId > 0) {
                        m_chatRepo->appendMessage(m_activeConvId, QStringLiteral("assistant"), finalReply);
                    } else {
                        AIMessage msg;
                        msg.role = QStringLiteral("assistant");
                        msg.content = finalReply;
                        msg.createdAt = currentUtcMs();
                        m_ephemeralHistory.append(msg);
                    }

                    if (crisisDetected) {
                        m_crisisSupportCard->show();
                    }

                    m_sendBtn->setEnabled(true);
                    m_stopBtn->setEnabled(false);
                    m_chatView->scrollToBottom();
                });

        connect(m_aiService, &AIService::requestFailed, this,
                [this](quint64 reqId, const QString& errorMessage) {
                    if (reqId != m_activeReqId) {
                        return;
                    }
                    m_activeReqId = 0;
                    m_bubbleModel->updateLastAssistantContent(tr("Unable to respond: %1").arg(errorMessage));
                    m_sendBtn->setEnabled(true);
                    m_stopBtn->setEnabled(false);
                });
    }

    if (m_settingsRepo) {
        connect(m_settingsRepo, &SettingsRepository::settingChanged, this, [this](const QString& key) {
            if (key == QStringLiteral("ai_enabled") || key == QStringLiteral("ai_model_profile")
                || key == QStringLiteral("ai_save_history")) {
                refreshConversations();
            }
        });
    }
    if (m_modelManager) {
        connect(m_modelManager, &ModelManager::downloadSucceeded, this, [this](const QString&, const QString&) {
            updateModelAvailabilityBanner();
        });
        connect(m_modelManager, &ModelManager::modelDeleted, this, [this](const QString&) {
            updateModelAvailabilityBanner();
        });
    }
}

void CompanionWidget::updateModelAvailabilityBanner()
{
    const bool ready = m_aiService && m_aiService->isModelReadyOnDisk();
    m_modelMissingBanner->setVisible(!ready);
    m_sendBtn->setEnabled(ready && m_activeReqId == 0);
}

void CompanionWidget::refreshConversations()
{
    updateModelAvailabilityBanner();

    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    m_convList->blockSignals(true);
    m_convList->clear();
    m_conversations.clear();

    if (!saveHistory) {
        m_activeConvId = 0;
        m_convList->addItem(tr("Private Session (RAM only)"));
        m_convList->setCurrentRow(0);
        m_convList->blockSignals(false);
        m_bubbleModel->setMessages(m_ephemeralHistory);
        m_chatView->scrollToBottom();
        return;
    }

    if (m_chatRepo) {
        m_conversations = m_chatRepo->fetchConversations();
        if (m_conversations.isEmpty()) {
            const qint64 id = m_chatRepo->createConversation(tr("Companion Chat"));
            m_conversations = m_chatRepo->fetchConversations();
            m_activeConvId = id;
        }
        int selectRow = 0;
        for (int i = 0; i < m_conversations.size(); ++i) {
            m_convList->addItem(m_conversations[i].title);
            if (m_conversations[i].id == m_activeConvId) {
                selectRow = i;
            }
        }
        if (!m_conversations.isEmpty()) {
            m_activeConvId = m_conversations[selectRow].id;
            m_convList->setCurrentRow(selectRow);
            m_bubbleModel->setMessages(m_chatRepo->fetchMessages(m_activeConvId));
        } else {
            m_bubbleModel->clear();
        }
    }

    m_convList->blockSignals(false);
    m_chatView->scrollToBottom();
}

void CompanionWidget::onNewConversation()
{
    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    if (!saveHistory) {
        m_ephemeralHistory.clear();
        m_bubbleModel->clear();
        m_crisisSupportCard->hide();
        return;
    }

    if (!m_chatRepo) {
        return;
    }
    const qint64 newId = m_chatRepo->createConversation(tr("Chat %1").arg(m_conversations.size() + 1));
    m_activeConvId = newId;
    m_crisisSupportCard->hide();
    refreshConversations();
}

void CompanionWidget::onRenameConversation()
{
    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    if (!saveHistory || !m_chatRepo || m_activeConvId <= 0) {
        return;
    }
    const int row = m_convList->currentRow();
    if (row < 0 || row >= m_conversations.size()) {
        return;
    }
    bool ok = false;
    const QString title = QInputDialog::getText(
        this,
        tr("Rename Conversation"),
        tr("New title:"),
        QLineEdit::Normal,
        m_conversations[row].title,
        &ok);
    if (ok && !title.trimmed().isEmpty()) {
        m_chatRepo->renameConversation(m_activeConvId, title.trimmed());
        refreshConversations();
    }
}

void CompanionWidget::onDeleteConversation()
{
    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    if (!saveHistory) {
        m_ephemeralHistory.clear();
        m_bubbleModel->clear();
        return;
    }
    if (!m_chatRepo || m_activeConvId <= 0) {
        return;
    }
    const auto confirm = QMessageBox::question(
        this,
        tr("Delete Conversation"),
        tr("Delete this conversation permanently from your encrypted vault?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirm == QMessageBox::Yes) {
        m_chatRepo->deleteConversation(m_activeConvId);
        m_activeConvId = 0;
        refreshConversations();
    }
}

void CompanionWidget::onConversationSelected(int row)
{
    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    if (!saveHistory) {
        m_bubbleModel->setMessages(m_ephemeralHistory);
        return;
    }
    if (!m_chatRepo || row < 0 || row >= m_conversations.size()) {
        return;
    }
    m_activeConvId = m_conversations[row].id;
    m_bubbleModel->setMessages(m_chatRepo->fetchMessages(m_activeConvId));
    m_chatView->scrollToBottom();
}

void CompanionWidget::onSendClicked()
{
    if (!m_aiService || m_activeReqId != 0) {
        return;
    }
    if (!m_aiService->isModelReadyOnDisk()) {
        updateModelAvailabilityBanner();
        return;
    }

    const QString userText = m_inputEdit->text().trimmed();
    if (userText.isEmpty()) {
        return;
    }
    m_inputEdit->clear();

    const bool saveHistory = !m_settingsRepo || m_settingsRepo->aiSaveHistory();
    if (saveHistory && m_chatRepo && m_activeConvId <= 0) {
        m_activeConvId = m_chatRepo->createConversation(tr("Companion Chat"));
        refreshConversations();
    }

    // Snapshot prior history before appending user message + placeholder
    const QVector<AIMessage> priorHistory = m_bubbleModel->messages();

    AIMessage userMsg;
    userMsg.conversationId = m_activeConvId;
    userMsg.role = QStringLiteral("user");
    userMsg.content = userText;
    userMsg.createdAt = currentUtcMs();

    if (saveHistory && m_chatRepo && m_activeConvId > 0) {
        m_chatRepo->appendMessage(m_activeConvId, QStringLiteral("user"), userText);
    } else {
        m_ephemeralHistory.append(userMsg);
    }
    m_bubbleModel->appendMessage(userMsg);

    AIMessage assistantPlaceholder;
    assistantPlaceholder.conversationId = m_activeConvId;
    assistantPlaceholder.role = QStringLiteral("assistant");
    assistantPlaceholder.content = tr("Thinking locally…");
    assistantPlaceholder.createdAt = currentUtcMs();
    m_bubbleModel->appendMessage(assistantPlaceholder);
    m_chatView->scrollToBottom();

    // Privacy §4.12: share ONLY latest mood label (never journal notes!)
    QString latestMoodLabel;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            if (auto def = findMoodDefinition(latest->moodKey)) {
                latestMoodLabel = def->label;
            }
        }
    }

    // Ensure AIService reflects current enabled state before dispatching
    if (m_settingsRepo && m_settingsRepo->aiEnabled() && !m_aiService->isEnabled()) {
        m_aiService->setEnabled(true);
    }

    bool userCrisis = false;
    m_sendBtn->setEnabled(false);
    m_stopBtn->setEnabled(true);
    m_activeReqId = m_aiService->sendChatMessage(priorHistory, userText, latestMoodLabel, &userCrisis);
    if (userCrisis) {
        m_crisisSupportCard->show();
    }
}

void CompanionWidget::onStopClicked()
{
    if (m_aiService) {
        m_aiService->cancelCurrent();
    }
    m_activeReqId = 0;
    m_stopBtn->setEnabled(false);
    updateModelAvailabilityBanner();
}

void CompanionWidget::clearForLock()
{
    m_activeReqId = 0;
    m_activeConvId = 0;
    m_conversations.clear();
    m_ephemeralHistory.clear();
    m_convList->clear();
    m_bubbleModel->clear();
    m_inputEdit->clear();
    m_crisisSupportCard->hide();
    m_sendBtn->setEnabled(true);
    m_stopBtn->setEnabled(false);
}

} // namespace moodboost
