// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/MoodJournalWidget.h"

#include "core/Types.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QSizePolicy>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace moodboost {

namespace {

void repolishJournalWidget(QWidget* w)
{
    if (!w) {
        return;
    }
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

class MoodEntryDelegate : public QStyledItemDelegate {
public:
    explicit MoodEntryDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect r = option.rect.adjusted(4, 4, -4, -4);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;

        QColor bg = option.palette.base().color();
        QColor border = option.palette.mid().color();
        if (selected) {
            bg = option.palette.highlight().color();
            bg.setAlpha(36);
            border = option.palette.highlight().color();
        } else if (hovered) {
            bg = option.palette.alternateBase().color();
        }
        painter->setBrush(bg);
        painter->setPen(QPen(border, selected ? 1.5 : 1.0));
        painter->drawRoundedRect(r, 10, 10);

        const QIcon moodIcon = index.data(Qt::DecorationRole).value<QIcon>();
        const QString label = index.data(MoodListModel::LabelRole).toString();
        const QString dtStr = index.data(MoodListModel::LocalDateTimeStringRole).toString();
        const QString note = index.data(MoodListModel::NoteRole).toString().trimmed();
        const QString refl = index.data(MoodListModel::ReflectionRole).toString().trimmed();

        const QRect inner = r.adjusted(14, 10, -14, -10);
        int y = inner.top();

        QFont headerFont = option.font;
        headerFont.setBold(true);
        painter->setFont(headerFont);
        painter->setPen(option.palette.text().color());
        const QFontMetrics hfm(headerFont);
        const int rowH = qMax(20, hfm.height());
        int textLeft = inner.left();
        if (!moodIcon.isNull()) {
            const QRect iconRect(inner.left(), y + (rowH - 20) / 2, 20, 20);
            moodIcon.paint(painter, iconRect, Qt::AlignCenter);
            textLeft += 28;
        }
        painter->drawText(QRect(textLeft, y, inner.width() / 2, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter, label);

        QFont metaFont = option.font;
        metaFont.setPointSizeF(qMax(8.0, option.font.pointSizeF() - 1.0));
        painter->setFont(metaFont);
        painter->setPen(option.palette.placeholderText().color());
        painter->drawText(QRect(inner.left(), y, inner.width(), rowH),
                          Qt::AlignRight | Qt::AlignVCenter, dtStr);
        y += rowH + 6;

        painter->setFont(option.font);
        painter->setPen(option.palette.text().color());
        const QFontMetrics fm(option.font);

        if (!note.isEmpty()) {
            const QRect noteRect = fm.boundingRect(QRect(inner.left(), y, inner.width(), 600), Qt::TextWordWrap, note);
            painter->drawText(QRect(inner.left(), y, inner.width(), noteRect.height()), Qt::TextWordWrap, note);
            y += noteRect.height() + 6;
        }

        if (!refl.isEmpty()) {
            QFont rf = metaFont;
            rf.setItalic(true);
            painter->setFont(rf);
            painter->setPen(option.palette.link().color());
            const QString reflText = QObject::tr("Reflection: %1").arg(refl);
            const QFontMetrics rfm(rf);
            const QRect reflRect = rfm.boundingRect(QRect(inner.left(), y, inner.width(), 600), Qt::TextWordWrap, reflText);
            painter->drawText(QRect(inner.left(), y, inner.width(), reflRect.height()), Qt::TextWordWrap, reflText);
        }

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int width = qMax(260, option.rect.width() > 0 ? option.rect.width() : 520);
        const int textWidth = width - 36;

        QFont headerFont = option.font;
        headerFont.setBold(true);
        const QFontMetrics hfm(headerFont);
        int h = 30 + hfm.height();

        const QString note = index.data(MoodListModel::NoteRole).toString().trimmed();
        if (!note.isEmpty()) {
            const QFontMetrics fm(option.font);
            h += fm.boundingRect(QRect(0, 0, textWidth, 600), Qt::TextWordWrap, note).height() + 6;
        }

        const QString refl = index.data(MoodListModel::ReflectionRole).toString().trimmed();
        if (!refl.isEmpty()) {
            QFont rf = option.font;
            rf.setPointSizeF(qMax(8.0, option.font.pointSizeF() - 1.0));
            rf.setItalic(true);
            const QFontMetrics rfm(rf);
            h += rfm.boundingRect(QRect(0, 0, textWidth, 600), Qt::TextWordWrap, QObject::tr("Reflection: %1").arg(refl)).height() + 6;
        }

        return QSize(width, qMax(54, h));
    }
};

} // namespace

MoodJournalWidget::MoodJournalWidget(MoodRepository* moodRepo,
                                     SettingsRepository* settingsRepo,
                                     AIService* aiService,
                                     QWidget* parent)
    : QWidget(parent)
    , m_moodRepo(moodRepo)
    , m_settingsRepo(settingsRepo)
    , m_aiService(aiService)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(18);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("Mood Journal"), this);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLbl);

    auto* subLbl = new QLabel(tr("Record how you feel, add private reflections, and review your emotional timeline."), this);
    subLbl->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(subLbl);
    root->addLayout(headerCol);

    // Logger Card — 5-column aligned grid + live selection badge
    auto* loggerCard = new QFrame(this);
    loggerCard->setProperty("card", true);
    auto* loggerLayout = new QVBoxLayout(loggerCard);
    loggerLayout->setContentsMargins(20, 18, 20, 18);
    loggerLayout->setSpacing(12);

    auto* loggerHeader = new QHBoxLayout();
    loggerHeader->setSpacing(12);

    auto* howFeelLbl = new QLabel(tr("How are you feeling right now?"), loggerCard);
    howFeelLbl->setProperty("role", QStringLiteral("cardTitle"));
    loggerHeader->addWidget(howFeelLbl);

    auto* moodBadge = new QLabel(tr("Select a mood"), loggerCard);
    moodBadge->setObjectName(QStringLiteral("journalMoodSelectionBadge"));
    moodBadge->setProperty("role", QStringLiteral("moodBadge"));
    moodBadge->setProperty("active", false);
    loggerHeader->addWidget(moodBadge);

    loggerHeader->addStretch(1);

    m_moreEmotionsBtn = new QPushButton(tr("Show more emotions"), loggerCard);
    m_moreEmotionsBtn->setCheckable(true);
    m_moreEmotionsBtn->setCursor(Qt::PointingHandCursor);
    m_moreEmotionsBtn->setAccessibleName(tr("Show more emotions"));
    loggerHeader->addWidget(m_moreEmotionsBtn);
    loggerLayout->addLayout(loggerHeader);

    m_moodGroup = new QButtonGroup(this);
    m_moodGroup->setExclusive(true);

    constexpr int kMoodGridColumns = 5;
    auto* primaryGrid = new QGridLayout();
    primaryGrid->setContentsMargins(0, 0, 0, 0);
    primaryGrid->setHorizontalSpacing(10);
    primaryGrid->setVerticalSpacing(10);
    for (int c = 0; c < kMoodGridColumns; ++c) {
        primaryGrid->setColumnStretch(c, 1);
    }

    m_secondaryMoodsBox = new QWidget(loggerCard);
    m_secondaryMoodsBox->setProperty("transparent", true);
    auto* secondaryGrid = new QGridLayout(m_secondaryMoodsBox);
    secondaryGrid->setContentsMargins(0, 0, 0, 0);
    secondaryGrid->setHorizontalSpacing(10);
    secondaryGrid->setVerticalSpacing(10);
    for (int c = 0; c < kMoodGridColumns; ++c) {
        secondaryGrid->setColumnStretch(c, 1);
    }
    m_secondaryMoodsBox->hide();

    const auto& defs = allMoodDefinitions();
    int priIdx = 0;
    int secIdx = 0;
    for (int i = 0; i < defs.size(); ++i) {
        const auto& d = defs[i];
        auto* btn = new QPushButton(d.label, loggerCard);
        btn->setIcon(QIcon(d.iconPath));
        btn->setIconSize(QSize(20, 20));
        btn->setCheckable(true);
        btn->setProperty("mood", true);
        btn->setProperty("moodKey", d.key);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(34);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setAccessibleName(tr("Mood: %1").arg(d.label));
        m_moodGroup->addButton(btn, i);
        if (d.primary) {
            primaryGrid->addWidget(btn, priIdx / kMoodGridColumns, priIdx % kMoodGridColumns);
            ++priIdx;
        } else {
            secondaryGrid->addWidget(btn, secIdx / kMoodGridColumns, secIdx % kMoodGridColumns);
            ++secIdx;
        }
    }

    loggerLayout->addLayout(primaryGrid);
    loggerLayout->addWidget(m_secondaryMoodsBox);

    connect(m_moodGroup, &QButtonGroup::buttonToggled, this, [moodBadge](QAbstractButton* btn, bool checked) {
        if (checked && btn) {
            moodBadge->setText(QObject::tr("Selected: %1").arg(btn->text().simplified()));
            moodBadge->setProperty("active", true);
            repolishJournalWidget(moodBadge);
        }
        if (btn) {
            repolishJournalWidget(btn);
        }
    });

    connect(m_moreEmotionsBtn, &QPushButton::toggled, this, [this](bool checked) {
        m_secondaryMoodsBox->setVisible(checked);
        m_moreEmotionsBtn->setText(checked ? tr("Show fewer emotions") : tr("Show more emotions"));
    });

    m_noteEditor = new QPlainTextEdit(loggerCard);
    m_noteEditor->setPlaceholderText(tr("Write about what's on your mind (optional)..."));
    m_noteEditor->setFixedHeight(92);
    m_noteEditor->setAccessibleName(tr("Journal note"));
    loggerLayout->addWidget(m_noteEditor);

    auto* actionRow = new QHBoxLayout();
    actionRow->setSpacing(10);
    m_reflectBtn = new QPushButton(tr("Reflect with Local AI"), loggerCard);
    m_reflectBtn->setCursor(Qt::PointingHandCursor);
    m_reflectBtn->setAccessibleName(tr("Generate optional AI reflection for your last entry"));
    m_reflectBtn->hide();
    actionRow->addWidget(m_reflectBtn);
    actionRow->addStretch(1);

    m_saveBtn = new QPushButton(tr("Save Entry"), loggerCard);
    m_saveBtn->setProperty("primary", true);
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    m_saveBtn->setAccessibleName(tr("Save mood journal entry"));
    actionRow->addWidget(m_saveBtn);
    loggerLayout->addLayout(actionRow);
    root->addWidget(loggerCard);

    // Optional AI Reflection Card (never automatic!)
    m_reflectionCard = new QFrame(this);
    m_reflectionCard->setProperty("card", true);
    m_reflectionCard->hide();
    auto* reflLayout = new QVBoxLayout(m_reflectionCard);
    reflLayout->setContentsMargins(20, 16, 20, 16);
    reflLayout->setSpacing(10);

    auto* reflHeader = new QLabel(tr("Private Local Reflection"), m_reflectionCard);
    reflHeader->setProperty("role", QStringLiteral("cardTitle"));
    reflLayout->addWidget(reflHeader);

    m_reflectionLabel = new QLabel(m_reflectionCard);
    m_reflectionLabel->setWordWrap(true);
    reflLayout->addWidget(m_reflectionLabel);

    auto* crisisBtn = new QPushButton(tr("Open Support Resources"), m_reflectionCard);
    crisisBtn->setObjectName(QStringLiteral("journalCrisisBtn"));
    crisisBtn->setProperty("primary", true);
    crisisBtn->setCursor(Qt::PointingHandCursor);
    crisisBtn->setAccessibleName(tr("Open support resources"));
    crisisBtn->hide();
    connect(crisisBtn, &QPushButton::clicked, this, &MoodJournalWidget::supportResourcesRequested);

    auto* reflBtnRow = new QHBoxLayout();
    reflBtnRow->setSpacing(10);
    m_saveReflectionBtn = new QPushButton(tr("Save reflection"), m_reflectionCard);
    m_saveReflectionBtn->setProperty("primary", true);
    m_saveReflectionBtn->setCursor(Qt::PointingHandCursor);
    m_saveReflectionBtn->setAccessibleName(tr("Save reflection to entry"));
    auto* dismissReflBtn = new QPushButton(tr("Dismiss"), m_reflectionCard);
    dismissReflBtn->setCursor(Qt::PointingHandCursor);
    dismissReflBtn->setAccessibleName(tr("Dismiss reflection"));
    reflBtnRow->addWidget(m_saveReflectionBtn);
    reflBtnRow->addWidget(crisisBtn);
    reflBtnRow->addStretch(1);
    reflBtnRow->addWidget(dismissReflBtn);
    reflLayout->addLayout(reflBtnRow);
    root->addWidget(m_reflectionCard);

    connect(dismissReflBtn, &QPushButton::clicked, this, [this]() {
        m_reflectionCard->hide();
        m_pendingReflectionText.clear();
    });

    // History Card
    auto* historyCard = new QFrame(this);
    historyCard->setProperty("card", true);
    auto* historyLayout = new QVBoxLayout(historyCard);
    historyLayout->setContentsMargins(20, 18, 20, 18);
    historyLayout->setSpacing(10);

    auto* histHeaderRow = new QHBoxLayout();
    auto* histLabel = new QLabel(tr("Journal History"), historyCard);
    histLabel->setProperty("role", QStringLiteral("cardTitle"));
    histHeaderRow->addWidget(histLabel);
    histHeaderRow->addStretch(1);
    auto* histHint = new QLabel(tr("Right-click an entry to edit or delete"), historyCard);
    histHint->setProperty("role", QStringLiteral("muted"));
    histHeaderRow->addWidget(histHint);
    historyLayout->addLayout(histHeaderRow);

    m_listModel = new MoodListModel(m_moodRepo, this);
    m_historyView = new QListView(historyCard);
    m_historyView->setProperty("embedded", true);
    m_historyView->setModel(m_listModel);
    m_historyView->setItemDelegate(new MoodEntryDelegate(m_historyView));
    m_historyView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_historyView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_historyView->setResizeMode(QListView::Adjust);
    m_historyView->setAccessibleName(tr("Mood journal history"));
    historyLayout->addWidget(m_historyView, 1);

    root->addWidget(historyCard, 1);

    connect(m_saveBtn, &QPushButton::clicked, this, &MoodJournalWidget::onSaveEntry);
    connect(m_reflectBtn, &QPushButton::clicked, this, &MoodJournalWidget::onReflectClicked);
    connect(m_saveReflectionBtn, &QPushButton::clicked, this, &MoodJournalWidget::onSaveReflectionClicked);
    connect(m_historyView, &QListView::customContextMenuRequested, this, &MoodJournalWidget::onHistoryContextMenu);

    if (m_moodRepo) {
        connect(m_moodRepo, &MoodRepository::moodsChanged, m_listModel, &MoodListModel::reload);
    }

    if (m_aiService) {
        connect(m_aiService, &AIService::reflectionFinished, this,
                [this](quint64 reqId, const QString& reflectionText, bool crisisDetected) {
                    if (reqId != m_pendingReflectionReqId) {
                        return;
                    }
                    m_pendingReflectionReqId = 0;
                    m_pendingReflectionText = reflectionText;
                    m_reflectionLabel->setText(reflectionText);
                    m_saveReflectionBtn->setText(tr("Save reflection"));
                    m_saveReflectionBtn->setEnabled(!reflectionText.trimmed().isEmpty());
                    m_reflectBtn->setEnabled(true);
                    if (auto* cBtn = m_reflectionCard->findChild<QPushButton*>(QStringLiteral("journalCrisisBtn"))) {
                        cBtn->setVisible(crisisDetected);
                    }
                });

        connect(m_aiService, &AIService::requestFailed, this,
                [this](quint64 reqId, const QString& errorMessage) {
                    if (reqId != m_pendingReflectionReqId) {
                        return;
                    }
                    m_pendingReflectionReqId = 0;
                    m_reflectBtn->setEnabled(true);
                    m_saveReflectionBtn->setEnabled(false);
                    m_reflectionLabel->setText(tr("Could not generate reflection: %1").arg(errorMessage));
                });
    }
}

void MoodJournalWidget::refreshView()
{
    if (m_listModel) {
        m_listModel->reload();
    }
    const bool aiReady = m_settingsRepo && m_settingsRepo->aiEnabled() && m_aiService && m_aiService->isModelReadyOnDisk();
    if (!aiReady) {
        m_reflectBtn->hide();
    }
}

void MoodJournalWidget::onSaveEntry()
{
    if (!m_moodRepo) {
        return;
    }

    auto* checked = m_moodGroup->checkedButton();
    if (!checked) {
        QMessageBox::information(this, tr("Select a Mood"), tr("Please click one of the mood buttons above before saving."));
        return;
    }

    const QString key = checked->property("moodKey").toString();
    const auto def = findMoodDefinition(key);
    const QString note = m_noteEditor->toPlainText().trimmed();

    MoodEntry entry;
    entry.moodKey = key;
    entry.valence = def ? def->valence : 0;
    entry.note = note;
    entry.createdAt = currentUtcMs();
    entry.tzOffsetMin = currentTzOffsetMinutes();

    m_lastLoggedEntryId = m_moodRepo->insert(entry);
    m_noteEditor->clear();
    m_moodGroup->setExclusive(false);
    checked->setChecked(false);
    m_moodGroup->setExclusive(true);
    repolishJournalWidget(checked);

    if (auto* badge = findChild<QLabel*>(QStringLiteral("journalMoodSelectionBadge"))) {
        badge->setText(tr("Entry saved!"));
        badge->setProperty("active", true);
        repolishJournalWidget(badge);
    }

    m_reflectionCard->hide();
    m_pendingReflectionText.clear();
    if (auto* cBtn = m_reflectionCard->findChild<QPushButton*>(QStringLiteral("journalCrisisBtn"))) {
        cBtn->hide();
    }

    const bool canReflect = !note.isEmpty() && m_settingsRepo && m_settingsRepo->aiEnabled()
                            && m_aiService && m_aiService->isModelReadyOnDisk();
    m_reflectBtn->setVisible(canReflect);
    m_reflectBtn->setEnabled(canReflect);
}

void MoodJournalWidget::onReflectClicked()
{
    if (!m_moodRepo || !m_aiService || m_lastLoggedEntryId <= 0) {
        return;
    }
    const auto entryOpt = m_moodRepo->findById(m_lastLoggedEntryId);
    if (!entryOpt.has_value() || entryOpt->note.trimmed().isEmpty()) {
        return;
    }

    const bool crisisInNote = m_aiService->safetyFilter().detectCrisis(entryOpt->note);
    if (auto* cBtn = m_reflectionCard->findChild<QPushButton*>(QStringLiteral("journalCrisisBtn"))) {
        cBtn->setVisible(crisisInNote);
    }

    m_reflectBtn->setEnabled(false);
    m_saveReflectionBtn->setEnabled(false);
    m_saveReflectionBtn->setText(tr("Save reflection"));
    m_reflectionLabel->setText(tr("Generating gentle reflection locally..."));
    m_reflectionCard->show();

    m_pendingReflectionReqId = m_aiService->requestReflection(entryOpt->note, QStringLiteral("mood"));
}

void MoodJournalWidget::onSaveReflectionClicked()
{
    if (!m_moodRepo || m_lastLoggedEntryId <= 0 || m_pendingReflectionText.trimmed().isEmpty()) {
        return;
    }
    if (m_moodRepo->saveReflection(m_lastLoggedEntryId, m_pendingReflectionText)) {
        m_saveReflectionBtn->setEnabled(false);
        m_saveReflectionBtn->setText(tr("Saved"));
    }
}

void MoodJournalWidget::onHistoryContextMenu(const QPoint& pos)
{
    if (!m_moodRepo) {
        return;
    }
    const QModelIndex idx = m_historyView->indexAt(pos);
    if (!idx.isValid()) {
        return;
    }

    const MoodEntry entry = idx.data(MoodListModel::FullEntryRole).value<MoodEntry>();
    QMenu menu(this);
    QAction* editAct = menu.addAction(tr("Edit Entry"));
    QAction* deleteAct = menu.addAction(tr("Delete Entry"));
    QAction* chosen = menu.exec(m_historyView->viewport()->mapToGlobal(pos));
    if (!chosen) {
        return;
    }

    if (chosen == editAct) {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Edit Mood Entry"));
        dlg.setMinimumWidth(420);
        auto* dl = new QVBoxLayout(&dlg);
        dl->setContentsMargins(22, 20, 22, 20);
        dl->setSpacing(10);

        dl->addWidget(new QLabel(tr("Mood:"), &dlg));
        auto* combo = new QComboBox(&dlg);
        combo->setIconSize(QSize(18, 18));
        combo->setAccessibleName(tr("Select mood"));
        for (const auto& d : allMoodDefinitions()) {
            combo->addItem(QIcon(d.iconPath), d.label, d.key);
        }
        const int curIdx = combo->findData(entry.moodKey);
        if (curIdx >= 0) {
            combo->setCurrentIndex(curIdx);
        }
        dl->addWidget(combo);

        dl->addWidget(new QLabel(tr("Note:"), &dlg));
        auto* noteEdit = new QPlainTextEdit(&dlg);
        noteEdit->setPlainText(entry.note);
        noteEdit->setAccessibleName(tr("Edit mood note"));
        dl->addWidget(noteEdit);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
        dl->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

        if (dlg.exec() == QDialog::Accepted) {
            const QString newKey = combo->currentData().toString();
            const auto def = findMoodDefinition(newKey);
            m_moodRepo->update(entry.id, newKey, def ? def->valence : entry.valence, noteEdit->toPlainText().trimmed());
        }
    } else if (chosen == deleteAct) {
        const auto confirm = QMessageBox::question(
            this,
            tr("Delete Mood Entry"),
            tr("Delete this mood entry permanently from your encrypted vault?"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (confirm == QMessageBox::Yes) {
            m_moodRepo->remove(entry.id);
            if (entry.id == m_lastLoggedEntryId) {
                m_lastLoggedEntryId = 0;
                m_reflectBtn->hide();
                m_reflectionCard->hide();
            }
        }
    }
}

void MoodJournalWidget::clearForLock()
{
    m_noteEditor->clear();
    m_reflectionCard->hide();
    m_reflectionLabel->clear();
    m_pendingReflectionText.clear();
    m_pendingReflectionReqId = 0;
    m_lastLoggedEntryId = 0;
    m_reflectBtn->hide();
    if (auto* cBtn = m_reflectionCard->findChild<QPushButton*>(QStringLiteral("journalCrisisBtn"))) {
        cBtn->hide();
    }
    if (auto* checked = m_moodGroup->checkedButton()) {
        m_moodGroup->setExclusive(false);
        checked->setChecked(false);
        m_moodGroup->setExclusive(true);
        repolishJournalWidget(checked);
    }
    if (auto* badge = findChild<QLabel*>(QStringLiteral("journalMoodSelectionBadge"))) {
        badge->setText(tr("Select a mood"));
        badge->setProperty("active", false);
        repolishJournalWidget(badge);
    }
    if (m_listModel) {
        m_listModel->clearForLock();
    }
}

} // namespace moodboost
