// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "models/TaskModel.h"
#include "repositories/TaskRepository.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

namespace moodboost {

class TasksWidget : public QWidget {
    Q_OBJECT

public:
    explicit TasksWidget(TaskRepository* taskRepo, QWidget* parent = nullptr);

    void refreshTasks();
    void clearForLock();

signals:
    void focusPhaseCompleted(const QString& genericNotification);

private slots:
    void onQuickAdd();
    void onEditSelectedTask();
    void onDeleteSelectedTask();
    void onPomodoroStartPause();
    void onPomodoroReset();
    void onPomodoroTick();

private:
    void updateDragDropState();
    void updatePomodoroLabel();

    enum class PomodoroPhase { Focus, ShortBreak, LongBreak };

    TaskRepository* m_taskRepo = nullptr;
    TaskModel* m_taskModel = nullptr;
    TaskFilterProxyModel* m_proxyModel = nullptr;

    QLineEdit* m_quickAddEdit = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QButtonGroup* m_viewGroup = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QLabel* m_reorderHintLabel = nullptr;
    QListView* m_listView = nullptr;

    // Pomodoro Focus Timer (§4.8): 25m focus / 5m break / 15m long break after 4 cycles
    QLabel* m_focusTaskLabel = nullptr;
    QLabel* m_pomodoroClockLabel = nullptr;
    QPushButton* m_pomodoroStartBtn = nullptr;
    QTimer m_pomodoroTimer;
    PomodoroPhase m_phase = PomodoroPhase::Focus;
    int m_remainingSec = 25 * 60;
    int m_completedFocusCycles = 0;
    bool m_pomodoroRunning = false;
};

} // namespace moodboost
