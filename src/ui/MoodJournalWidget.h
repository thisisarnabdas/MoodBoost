// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "models/MoodListModel.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"

#include <QButtonGroup>
#include <QFrame>
#include <QLabel>
#include <QListView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

namespace moodboost {

class MoodJournalWidget : public QWidget {
    Q_OBJECT

public:
    explicit MoodJournalWidget(MoodRepository* moodRepo,
                               SettingsRepository* settingsRepo,
                               AIService* aiService,
                               QWidget* parent = nullptr);

    void refreshView();
    void clearForLock();

signals:
    void supportResourcesRequested();

private slots:
    void onSaveEntry();
    void onReflectClicked();
    void onSaveReflectionClicked();
    void onHistoryContextMenu(const QPoint& pos);

private:
    MoodRepository* m_moodRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    AIService* m_aiService = nullptr;

    QButtonGroup* m_moodGroup = nullptr;
    QWidget* m_secondaryMoodsBox = nullptr;
    QPushButton* m_moreEmotionsBtn = nullptr;
    QPlainTextEdit* m_noteEditor = nullptr;
    QPushButton* m_saveBtn = nullptr;
    QPushButton* m_reflectBtn = nullptr;

    QFrame* m_reflectionCard = nullptr;
    QLabel* m_reflectionLabel = nullptr;
    QPushButton* m_saveReflectionBtn = nullptr;

    MoodListModel* m_listModel = nullptr;
    QListView* m_historyView = nullptr;

    qint64 m_lastLoggedEntryId = 0;
    quint64 m_pendingReflectionReqId = 0;
    QString m_pendingReflectionText;
};

} // namespace moodboost
