// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "repositories/FeedbackRepository.h"

#include <QComboBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVector>

namespace moodboost {

class FeedbackDialog : public QDialog {
    Q_OBJECT

public:
    explicit FeedbackDialog(FeedbackRepository* repo, QWidget* parent = nullptr);

private slots:
    void setStarRating(int stars);
    void onSaveFeedback();
    void onExportPlaintext();
    void onSendByEmail();

private:
    FeedbackRepository* m_repo = nullptr;
    QComboBox* m_typeCombo = nullptr;
    QVector<QPushButton*> m_starBtns;
    QPlainTextEdit* m_messageEdit = nullptr;
    int m_rating = 5;
};

} // namespace moodboost
