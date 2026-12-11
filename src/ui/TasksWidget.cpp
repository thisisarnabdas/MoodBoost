// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TasksWidget.h"

#include "core/Types.h"

#include <QAction>
#include <QCheckBox>
#include <QDate>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QStyle>
#include <QVBoxLayout>

namespace moodboost {

namespace {

class TaskDialog : public QDialog {
public:
    explicit TaskDialog(const TaskItem& initial, QWidget* parent = nullptr)
        : QDialog(parent)
        , m_task(initial)
    {
        setWindowTitle(initial.id > 0 ? tr("Edit Task") : tr("New Task"));
        setMinimumWidth(440);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(22, 20, 22, 20);
        root->setSpacing(10);

        root->addWidget(new QLabel(tr("Title:"), this));
        m_titleEdit = new QLineEdit(initial.title, this);
        m_titleEdit->setAccessibleName(tr("Task title"));
        root->addWidget(m_titleEdit);

        root->addWidget(new QLabel(tr("Notes:"), this));
        m_notesEdit = new QPlainTextEdit(initial.notes, this);
        m_notesEdit->setFixedHeight(90);
        m_notesEdit->setAccessibleName(tr("Task notes"));
        root->addWidget(m_notesEdit);

        auto* dueRow = new QHBoxLayout();
        dueRow->setSpacing(12);
        m_hasDueCheck = new QCheckBox(tr("Has due date"), this);
        m_hasDueCheck->setAccessibleName(tr("Enable due date"));
        m_dueDateEdit = new QDateEdit(this);
        m_dueDateEdit->setCalendarPopup(true);
        m_dueDateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
        m_dueDateEdit->setAccessibleName(tr("Task due date"));

        const QDate parsed = QDate::fromString(initial.dueDate, QStringLiteral("yyyy-MM-dd"));
        if (parsed.isValid()) {
            m_hasDueCheck->setChecked(true);
            m_dueDateEdit->setDate(parsed);
            m_dueDateEdit->setEnabled(true);
        } else {
            m_hasDueCheck->setChecked(false);
            m_dueDateEdit->setDate(QDate::currentDate());
            m_dueDateEdit->setEnabled(false);
        }
        connect(m_hasDueCheck, &QCheckBox::toggled, m_dueDateEdit, &QDateEdit::setEnabled);

        dueRow->addWidget(m_hasDueCheck);
        dueRow->addWidget(m_dueDateEdit, 1);
        root->addLayout(dueRow);

        auto* prioRow = new QHBoxLayout();
        prioRow->setSpacing(12);
        prioRow->addWidget(new QLabel(tr("Priority:"), this));
        m_priorityCombo = new QComboBox(this);
        m_priorityCombo->addItem(tr("High"), static_cast<int>(TaskPriority::High));
        m_priorityCombo->addItem(tr("Medium"), static_cast<int>(TaskPriority::Medium));
        m_priorityCombo->addItem(tr("Low"), static_cast<int>(TaskPriority::Low));
        m_priorityCombo->setAccessibleName(tr("Task priority"));
        const int pIdx = m_priorityCombo->findData(initial.priority);
        m_priorityCombo->setCurrentIndex(pIdx >= 0 ? pIdx : 1);
        prioRow->addWidget(m_priorityCombo, 1);
        root->addLayout(prioRow);

        root->addWidget(new QLabel(tr("Tags (comma-separated, e.g. #work, #wellness):"), this));
        m_tagsEdit = new QLineEdit(initial.tags, this);
        m_tagsEdit->setAccessibleName(tr("Task tags"));
        root->addWidget(m_tagsEdit);

        m_completedCheck = new QCheckBox(tr("Completed"), this);
        m_completedCheck->setChecked(initial.isCompleted);
        m_completedCheck->setAccessibleName(tr("Task completed"));
        root->addWidget(m_completedCheck);

        root->addSpacing(4);
        auto* box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        root->addWidget(box);
        connect(box, &QDialogButtonBox::accepted, this, [this]() {
            if (m_titleEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Missing Title"), tr("Please enter a task title."));
                m_titleEdit->setFocus();
                return;
            }
            accept();
        });
        connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    TaskItem resultTask() const
    {
        TaskItem t = m_task;
        t.title = m_titleEdit->text().trimmed();
        t.notes = m_notesEdit->toPlainText().trimmed();
        t.dueDate = m_hasDueCheck->isChecked() ? m_dueDateEdit->date().toString(QStringLiteral("yyyy-MM-dd")) : QString();
        t.priority = m_priorityCombo->currentData().toInt();
        t.tags = TaskRepository::normalizeTags(m_tagsEdit->text());
        t.isCompleted = m_completedCheck->isChecked();
        t.updatedAt = currentUtcMs();
        if (t.isCompleted && !t.completedAt.has_value()) {
            t.completedAt = t.updatedAt;
        } else if (!t.isCompleted) {
            t.completedAt.reset();
        }
        return t;
    }

private:
    TaskItem m_task;
    QLineEdit* m_titleEdit = nullptr;
    QPlainTextEdit* m_notesEdit = nullptr;
    QCheckBox* m_hasDueCheck = nullptr;
    QDateEdit* m_dueDateEdit = nullptr;
    QComboBox* m_priorityCombo = nullptr;
    QLineEdit* m_tagsEdit = nullptr;
    QCheckBox* m_completedCheck = nullptr;
};

} // namespace

TasksWidget::TasksWidget(TaskRepository* taskRepo, QWidget* parent)
    : QWidget(parent)
    , m_taskRepo(taskRepo)
{
    setObjectName(QStringLiteral("PageCanvas"));
    m_taskModel = new TaskModel(m_taskRepo, this);
    m_proxyModel = new TaskFilterProxyModel(this);
    m_proxyModel->setSourceModel(m_taskModel);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("To-Do & Focus Timer"), this);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLbl);

    auto* subLbl = new QLabel(tr("Manage daily tasks, tags, and due dates alongside a 25-minute Pomodoro timer."), this);
    subLbl->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(subLbl);
    root->addLayout(headerCol);

    // Pomodoro Focus Card (§4.8)
    auto* pomoCard = new QFrame(this);
    pomoCard->setProperty("card", true);
    auto* pomoLayout = new QHBoxLayout(pomoCard);
    pomoLayout->setContentsMargins(20, 16, 20, 16);
    pomoLayout->setSpacing(16);

    auto* pomoInfoCol = new QVBoxLayout();
    pomoInfoCol->setSpacing(4);
    m_focusTaskLabel = new QLabel(tr("Focus Timer: Select a task below or focus freely"), pomoCard);
    m_focusTaskLabel->setProperty("role", QStringLiteral("sectionLabel"));
    pomoInfoCol->addWidget(m_focusTaskLabel);

    m_pomodoroClockLabel = new QLabel(pomoCard);
    m_pomodoroClockLabel->setProperty("role", QStringLiteral("metricValue"));
    pomoInfoCol->addWidget(m_pomodoroClockLabel);
    pomoLayout->addLayout(pomoInfoCol, 1);

    m_pomodoroStartBtn = new QPushButton(tr("Start Focus"), pomoCard);
    m_pomodoroStartBtn->setProperty("primary", true);
    m_pomodoroStartBtn->setCursor(Qt::PointingHandCursor);
    m_pomodoroStartBtn->setAccessibleName(tr("Start or pause Pomodoro focus timer"));
    auto* pomoResetBtn = new QPushButton(tr("Reset"), pomoCard);
    pomoResetBtn->setCursor(Qt::PointingHandCursor);
    pomoResetBtn->setAccessibleName(tr("Reset Pomodoro timer"));
    pomoLayout->addWidget(m_pomodoroStartBtn);
    pomoLayout->addWidget(pomoResetBtn);
    root->addWidget(pomoCard);

    // Tasks Workspace Card
    auto* tasksCard = new QFrame(this);
    tasksCard->setProperty("card", true);
    auto* tasksLayout = new QVBoxLayout(tasksCard);
    tasksLayout->setContentsMargins(20, 18, 20, 18);
    tasksLayout->setSpacing(12);

    // Quick add row
    auto* addRow = new QHBoxLayout();
    addRow->setSpacing(10);
    m_quickAddEdit = new QLineEdit(tasksCard);
    m_quickAddEdit->setPlaceholderText(tr("Quick-add a task and press Enter..."));
    m_quickAddEdit->setAccessibleName(tr("Quick add task"));
    addRow->addWidget(m_quickAddEdit, 1);

    auto* quickAddBtn = new QPushButton(tr("Add Task"), tasksCard);
    quickAddBtn->setProperty("primary", true);
    quickAddBtn->setCursor(Qt::PointingHandCursor);
    quickAddBtn->setAccessibleName(tr("Add task"));
    addRow->addWidget(quickAddBtn);
    tasksLayout->addLayout(addRow);

    // Filter chips + search + sort
    auto* controlsRow = new QHBoxLayout();
    controlsRow->setSpacing(8);

    m_viewGroup = new QButtonGroup(this);
    m_viewGroup->setExclusive(true);
    const QList<QPair<QString, TaskFilterProxyModel::ViewFilter>> filters = {
        {tr("Inbox / All"), TaskFilterProxyModel::ViewFilter::InboxAll},
        {tr("Today"), TaskFilterProxyModel::ViewFilter::Today},
        {tr("Upcoming"), TaskFilterProxyModel::ViewFilter::Upcoming},
        {tr("Completed"), TaskFilterProxyModel::ViewFilter::Completed}
    };
    for (int i = 0; i < filters.size(); ++i) {
        auto* btn = new QPushButton(filters[i].first, tasksCard);
        btn->setCheckable(true);
        btn->setProperty("chip", true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(tr("Filter tasks: %1").arg(filters[i].first));
        if (i == 0) {
            btn->setChecked(true);
        }
        m_viewGroup->addButton(btn, i);
        controlsRow->addWidget(btn);
    }

    controlsRow->addSpacing(8);

    m_searchEdit = new QLineEdit(tasksCard);
    m_searchEdit->setPlaceholderText(tr("Search tasks or #tags..."));
    m_searchEdit->setAccessibleName(tr("Search tasks"));
    controlsRow->addWidget(m_searchEdit, 1);

    auto* sortLbl = new QLabel(tr("Sort:"), tasksCard);
    sortLbl->setProperty("role", QStringLiteral("sectionLabel"));
    controlsRow->addWidget(sortLbl);

    m_sortCombo = new QComboBox(tasksCard);
    m_sortCombo->addItem(tr("Manual"), static_cast<int>(TaskFilterProxyModel::SortMode::Manual));
    m_sortCombo->addItem(tr("Due Date"), static_cast<int>(TaskFilterProxyModel::SortMode::DueDate));
    m_sortCombo->addItem(tr("Priority"), static_cast<int>(TaskFilterProxyModel::SortMode::Priority));
    m_sortCombo->addItem(tr("Created"), static_cast<int>(TaskFilterProxyModel::SortMode::Created));
    m_sortCombo->setAccessibleName(tr("Sort tasks by"));
    controlsRow->addWidget(m_sortCombo);
    tasksLayout->addLayout(controlsRow);

    m_reorderHintLabel = new QLabel(
        tr("Tip: Drag-and-drop reordering is active in Inbox / All with Manual sort and empty search."),
        tasksCard);
    m_reorderHintLabel->setProperty("role", QStringLiteral("muted"));
    m_reorderHintLabel->hide();
    tasksLayout->addWidget(m_reorderHintLabel);

    // Task ListView
    m_listView = new QListView(tasksCard);
    m_listView->setProperty("embedded", true);
    m_listView->setModel(m_proxyModel);
    m_listView->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_listView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_listView->setAccessibleName(tr("Tasks list"));
    tasksLayout->addWidget(m_listView, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(10);
    auto* editBtn = new QPushButton(tr("Edit Details…"), tasksCard);
    editBtn->setCursor(Qt::PointingHandCursor);
    editBtn->setAccessibleName(tr("Edit selected task details"));
    auto* deleteBtn = new QPushButton(tr("Delete Task"), tasksCard);
    deleteBtn->setProperty("danger", true);
    deleteBtn->setCursor(Qt::PointingHandCursor);
    deleteBtn->setAccessibleName(tr("Delete selected task"));
    bottomRow->addWidget(editBtn);
    bottomRow->addWidget(deleteBtn);
    bottomRow->addStretch(1);
    tasksLayout->addLayout(bottomRow);

    root->addWidget(tasksCard, 1);

    m_pomodoroTimer.setInterval(1000);
    updatePomodoroLabel();
    updateDragDropState();

    connect(m_viewGroup, &QButtonGroup::buttonToggled, this, [](QAbstractButton* b, bool) {
        if (b) {
            b->style()->unpolish(b);
            b->style()->polish(b);
            b->update();
        }
    });

    connect(m_quickAddEdit, &QLineEdit::returnPressed, this, &TasksWidget::onQuickAdd);
    connect(quickAddBtn, &QPushButton::clicked, this, &TasksWidget::onQuickAdd);
    connect(editBtn, &QPushButton::clicked, this, &TasksWidget::onEditSelectedTask);
    connect(deleteBtn, &QPushButton::clicked, this, &TasksWidget::onDeleteSelectedTask);
    connect(m_pomodoroStartBtn, &QPushButton::clicked, this, &TasksWidget::onPomodoroStartPause);
    connect(pomoResetBtn, &QPushButton::clicked, this, &TasksWidget::onPomodoroReset);
    connect(&m_pomodoroTimer, &QTimer::timeout, this, &TasksWidget::onPomodoroTick);

    connect(m_viewGroup, &QButtonGroup::idClicked, this, [this](int id) {
        static const TaskFilterProxyModel::ViewFilter modes[] = {
            TaskFilterProxyModel::ViewFilter::InboxAll,
            TaskFilterProxyModel::ViewFilter::Today,
            TaskFilterProxyModel::ViewFilter::Upcoming,
            TaskFilterProxyModel::ViewFilter::Completed
        };
        if (id >= 0 && id < 4) {
            m_proxyModel->setViewFilter(modes[id]);
            updateDragDropState();
        }
    });

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString& q) {
        m_proxyModel->setSearchQuery(q);
        updateDragDropState();
    });

    connect(m_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0) {
            const auto mode = static_cast<TaskFilterProxyModel::SortMode>(m_sortCombo->itemData(index).toInt());
            m_proxyModel->setSortMode(mode);
            updateDragDropState();
        }
    });

    connect(m_listView->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& cur, const QModelIndex&) {
                if (!cur.isValid()) {
                    m_focusTaskLabel->setText(tr("Focus Timer: Select a task below or focus freely"));
                    return;
                }
                const QString title = cur.data(TaskModel::TitleRole).toString();
                m_focusTaskLabel->setText(tr("Focus on: %1").arg(title));
            });

    connect(m_listView, &QListView::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex idx = m_listView->indexAt(pos);
        if (!idx.isValid()) {
            return;
        }
        m_listView->setCurrentIndex(idx);
        QMenu menu(this);
        QAction* editAct = menu.addAction(tr("Edit Task…"));
        QAction* delAct = menu.addAction(tr("Delete Task"));
        QAction* chosen = menu.exec(m_listView->viewport()->mapToGlobal(pos));
        if (chosen == editAct) {
            onEditSelectedTask();
        } else if (chosen == delAct) {
            onDeleteSelectedTask();
        }
    });

    if (m_taskRepo) {
        connect(m_taskRepo, &TaskRepository::tasksChanged, m_taskModel, &TaskModel::reload);
    }
}

void TasksWidget::refreshTasks()
{
    if (m_taskModel) {
        m_taskModel->reload();
    }
    updateDragDropState();
}

void TasksWidget::updateDragDropState()
{
    const bool allowed = m_proxyModel && m_proxyModel->isManualReorderAllowed();
    if (m_taskModel) {
        m_taskModel->setDragReorderEnabled(allowed);
    }
    m_listView->setDragEnabled(allowed);
    m_listView->setAcceptDrops(allowed);
    m_listView->setDropIndicatorShown(allowed);
    m_listView->setDragDropMode(allowed ? QAbstractItemView::InternalMove : QAbstractItemView::NoDragDrop);
    m_reorderHintLabel->setVisible(!allowed);
}

void TasksWidget::onQuickAdd()
{
    if (!m_taskRepo) {
        return;
    }
    const QString title = m_quickAddEdit->text().trimmed();
    if (title.isEmpty()) {
        return;
    }

    TaskItem t;
    t.title = title;
    t.priority = static_cast<int>(TaskPriority::Medium);
    t.createdAt = currentUtcMs();
    t.updatedAt = t.createdAt;
    m_taskRepo->insert(t);
    m_quickAddEdit->clear();
}

void TasksWidget::onEditSelectedTask()
{
    if (!m_taskRepo || !m_taskModel) {
        return;
    }
    const QModelIndex proxyIdx = m_listView->currentIndex();
    if (!proxyIdx.isValid()) {
        QMessageBox::information(this, tr("No Task Selected"), tr("Please select a task first."));
        return;
    }
    const QModelIndex srcIdx = m_proxyModel->mapToSource(proxyIdx);
    const auto taskOpt = m_taskModel->taskAt(srcIdx.row());
    if (!taskOpt.has_value()) {
        return;
    }

    TaskDialog dlg(*taskOpt, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_taskRepo->update(dlg.resultTask());
    }
}

void TasksWidget::onDeleteSelectedTask()
{
    if (!m_taskRepo) {
        return;
    }
    const QModelIndex proxyIdx = m_listView->currentIndex();
    if (!proxyIdx.isValid()) {
        QMessageBox::information(this, tr("No Task Selected"), tr("Please select a task to delete."));
        return;
    }
    const qint64 id = proxyIdx.data(TaskModel::IdRole).toLongLong();
    const QString title = proxyIdx.data(TaskModel::TitleRole).toString();
    const auto confirm = QMessageBox::question(
        this,
        tr("Delete Task"),
        tr("Delete \"%1\"?").arg(title),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirm == QMessageBox::Yes) {
        m_taskRepo->remove(id);
    }
}

void TasksWidget::onPomodoroStartPause()
{
    m_pomodoroRunning = !m_pomodoroRunning;
    if (m_pomodoroRunning) {
        m_pomodoroTimer.start();
    } else {
        m_pomodoroTimer.stop();
    }
    updatePomodoroLabel();
}

void TasksWidget::onPomodoroReset()
{
    m_pomodoroTimer.stop();
    m_pomodoroRunning = false;
    m_phase = PomodoroPhase::Focus;
    m_remainingSec = 25 * 60;
    m_completedFocusCycles = 0;
    updatePomodoroLabel();
}

void TasksWidget::onPomodoroTick()
{
    if (m_remainingSec > 0) {
        --m_remainingSec;
    }
    if (m_remainingSec <= 0) {
        m_pomodoroTimer.stop();
        m_pomodoroRunning = false;
        if (m_phase == PomodoroPhase::Focus) {
            ++m_completedFocusCycles;
            if (m_completedFocusCycles % 4 == 0) {
                m_phase = PomodoroPhase::LongBreak;
                m_remainingSec = 15 * 60;
                emit focusPhaseCompleted(tr("4 focus cycles complete! Time for a 15-minute break."));
            } else {
                m_phase = PomodoroPhase::ShortBreak;
                m_remainingSec = 5 * 60;
                emit focusPhaseCompleted(tr("Focus session complete! Time for a 5-minute break."));
            }
        } else {
            m_phase = PomodoroPhase::Focus;
            m_remainingSec = 25 * 60;
            emit focusPhaseCompleted(tr("Break finished! Ready for your next focus session."));
        }
    }
    updatePomodoroLabel();
}

void TasksWidget::updatePomodoroLabel()
{
    QString phaseStr;
    switch (m_phase) {
    case PomodoroPhase::Focus:
        phaseStr = tr("Focus");
        break;
    case PomodoroPhase::ShortBreak:
        phaseStr = tr("Short Break");
        break;
    case PomodoroPhase::LongBreak:
        phaseStr = tr("Long Break");
        break;
    }

    const int mins = m_remainingSec / 60;
    const int secs = m_remainingSec % 60;
    m_pomodoroClockLabel->setText(
        QStringLiteral("%1  •  %2:%3   (Cycles: %4)")
            .arg(phaseStr)
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'))
            .arg(m_completedFocusCycles));

    if (m_pomodoroRunning) {
        m_pomodoroStartBtn->setText(tr("Pause"));
    } else {
        m_pomodoroStartBtn->setText(m_phase == PomodoroPhase::Focus ? tr("Start Focus") : tr("Start Break"));
    }
}

void TasksWidget::clearForLock()
{
    m_pomodoroTimer.stop();
    m_pomodoroRunning = false;
    m_phase = PomodoroPhase::Focus;
    m_remainingSec = 25 * 60;
    m_completedFocusCycles = 0;
    updatePomodoroLabel();
    m_focusTaskLabel->setText(tr("Focus Timer: Select a task below or focus freely"));

    m_quickAddEdit->clear();
    m_searchEdit->clear();
    if (m_taskModel) {
        m_taskModel->clearForLock();
    }
}

} // namespace moodboost
