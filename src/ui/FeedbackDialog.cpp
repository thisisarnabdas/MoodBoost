// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/FeedbackDialog.h"

#include "services/ThemeService.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QSaveFile>
#include <QStyle>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace moodboost {

FeedbackDialog::FeedbackDialog(FeedbackRepository* repo, QWidget* parent)
    : QDialog(parent)
    , m_repo(repo)
{
    setWindowTitle(tr("Feedback"));
    setMinimumSize(480, 420);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 22);
    root->setSpacing(14);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("Share Your Feedback"), this);
    titleLbl->setProperty("role", QStringLiteral("dialogTitle"));
    headerCol->addWidget(titleLbl);

    auto* noteLbl = new QLabel(
        tr("Feedback is stored locally inside your encrypted vault unless you choose to export or email it."),
        this);
    noteLbl->setProperty("role", QStringLiteral("muted"));
    noteLbl->setWordWrap(true);
    headerCol->addWidget(noteLbl);
    root->addLayout(headerCol);

    auto* typeRow = new QHBoxLayout();
    typeRow->setSpacing(12);
    auto* catLbl = new QLabel(tr("Category:"), this);
    catLbl->setProperty("role", QStringLiteral("sectionLabel"));
    catLbl->setFixedWidth(74);
    typeRow->addWidget(catLbl);
    m_typeCombo = new QComboBox(this);
    m_typeCombo->addItems({tr("General"), tr("Bug"), tr("Suggestion")});
    m_typeCombo->setAccessibleName(tr("Feedback category"));
    typeRow->addWidget(m_typeCombo, 1);
    root->addLayout(typeRow);

    auto* starRow = new QHBoxLayout();
    starRow->setSpacing(8);
    auto* ratLbl = new QLabel(tr("Rating:"), this);
    ratLbl->setProperty("role", QStringLiteral("sectionLabel"));
    ratLbl->setFixedWidth(74);
    starRow->addWidget(ratLbl);
    m_starBtns.reserve(5);
    for (int i = 1; i <= 5; ++i) {
        auto* btn = new QPushButton(this);
        btn->setIconSize(QSize(20, 20));
        btn->setProperty("star", true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(tr("Rate %1 out of 5 stars").arg(i));
        connect(btn, &QPushButton::clicked, this, [this, i]() { setStarRating(i); });
        m_starBtns.append(btn);
        starRow->addWidget(btn);
    }
    starRow->addStretch(1);
    root->addLayout(starRow);
    setStarRating(5);

    auto* msgGroup = new QVBoxLayout();
    msgGroup->setSpacing(6);
    auto* msgLbl = new QLabel(tr("Message:"), this);
    msgLbl->setProperty("role", QStringLiteral("sectionLabel"));
    msgGroup->addWidget(msgLbl);
    m_messageEdit = new QPlainTextEdit(this);
    m_messageEdit->setPlaceholderText(tr("Tell us what works well or what could be improved..."));
    m_messageEdit->setAccessibleName(tr("Feedback message"));
    msgGroup->addWidget(m_messageEdit, 1);
    root->addLayout(msgGroup, 1);

    auto* btnRow = new QHBoxLayout();
    auto* exportBtn = new QPushButton(tr("Export as text…"), this);
    exportBtn->setAccessibleName(tr("Export feedback as plain text"));
    auto* emailBtn = new QPushButton(tr("Send by email…"), this);
    emailBtn->setAccessibleName(tr("Send feedback by email"));
    auto* saveBtn = new QPushButton(tr("Save to Vault"), this);
    saveBtn->setProperty("primary", true);
    saveBtn->setAccessibleName(tr("Save feedback to encrypted vault"));
    auto* closeBtn = new QPushButton(tr("Close"), this);
    closeBtn->setAccessibleName(tr("Close feedback dialog"));

    btnRow->addWidget(exportBtn);
    btnRow->addWidget(emailBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(saveBtn);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    connect(saveBtn, &QPushButton::clicked, this, &FeedbackDialog::onSaveFeedback);
    connect(exportBtn, &QPushButton::clicked, this, &FeedbackDialog::onExportPlaintext);
    connect(emailBtn, &QPushButton::clicked, this, &FeedbackDialog::onSendByEmail);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void FeedbackDialog::setStarRating(int stars)
{
    m_rating = qBound(1, stars, 5);
    for (int i = 0; i < m_starBtns.size(); ++i) {
        const bool filled = (i + 1) <= m_rating;
        ThemeService::setThemedIcon(m_starBtns[i], filled ? QStringLiteral(":/icons/ui/star_filled.svg")
                                                        : QStringLiteral(":/icons/ui/star_empty.svg"));
        m_starBtns[i]->setText(QString());
        m_starBtns[i]->setProperty("primary", filled);
        m_starBtns[i]->style()->unpolish(m_starBtns[i]);
        m_starBtns[i]->style()->polish(m_starBtns[i]);
    }
}

void FeedbackDialog::onSaveFeedback()
{
    const QString msg = m_messageEdit->toPlainText().trimmed();
    if (msg.isEmpty()) {
        QMessageBox::information(this, tr("Empty Feedback"), tr("Please write a message before saving."));
        m_messageEdit->setFocus();
        return;
    }

    if (m_repo) {
        FeedbackEntry entry;
        entry.type = m_typeCombo->currentText();
        entry.rating = m_rating;
        entry.message = msg;
        entry.createdAt = currentUtcMs();
        m_repo->insert(entry);
    }

    QMessageBox::information(this, tr("Feedback Saved"), tr("Thank you! Your feedback was saved to your encrypted vault."));
    m_messageEdit->clear();
}

void FeedbackDialog::onExportPlaintext()
{
    const auto choice = QMessageBox::warning(
        this,
        tr("Plaintext Export Warning"),
        tr("Exported feedback will be written as an unencrypted plain-text file on disk. Do you want to continue?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (choice != QMessageBox::Yes) {
        return;
    }

    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export Feedback as Text"),
        QStringLiteral("moodboost-feedback.txt"),
        tr("Text Files (*.txt);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    QString content;
    if (m_repo) {
        content = m_repo->formatAsPlainText();
    }
    const QString draft = m_messageEdit->toPlainText().trimmed();
    if (!draft.isEmpty()) {
        if (!content.isEmpty()) {
            content += QStringLiteral("\n---\n");
        }
        content += QStringLiteral("[%1] Rating: %2/5\n%3\n")
                       .arg(m_typeCombo->currentText())
                       .arg(m_rating)
                       .arg(draft);
    }

    if (content.isEmpty()) {
        QMessageBox::information(this, tr("Nothing to Export"), tr("There is no saved or drafted feedback to export."));
        return;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, tr("Export Failed"), tr("Could not open the target file for writing."));
        return;
    }
    file.write(content.toUtf8());
    if (!file.commit()) {
        QMessageBox::critical(this, tr("Export Failed"), tr("Failed to finalize the exported text file."));
        return;
    }

    QMessageBox::information(this, tr("Export Complete"), tr("Feedback exported to plain text."));
}

void FeedbackDialog::onSendByEmail()
{
#ifdef MOODBOOST_FEEDBACK_EMAIL
    const QString recipient = QStringLiteral(MOODBOOST_FEEDBACK_EMAIL);
#else
    const QString recipient = QStringLiteral("feedback@moodboost.example.org");
#endif

    QString body = m_messageEdit->toPlainText().trimmed();
    if (body.isEmpty() && m_repo) {
        body = m_repo->formatAsPlainText();
    }
    const QString subject = QStringLiteral("MoodBoost Feedback (%1, %2/5)")
                                .arg(m_typeCombo->currentText())
                                .arg(m_rating);

    QUrl mailtoUrl(QStringLiteral("mailto:") + recipient);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("subject"), subject);
    query.addQueryItem(QStringLiteral("body"), body);
    mailtoUrl.setQuery(query);

    if (!QDesktopServices::openUrl(mailtoUrl)) {
        QMessageBox::warning(
            this,
            tr("Email Client Unavailable"),
            tr("Could not launch your default email application. You can export your feedback as text instead."));
    }
}

} // namespace moodboost
