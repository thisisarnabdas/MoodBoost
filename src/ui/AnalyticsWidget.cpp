// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/AnalyticsWidget.h"

#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

namespace moodboost {

namespace {

QFrame* buildMetricCard(const QString& title, QLabel** valueLabelOut, QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setProperty("card", true);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(6);

    auto* titleLbl = new QLabel(title, card);
    titleLbl->setProperty("role", QStringLiteral("muted"));
    titleLbl->setWordWrap(true);
    layout->addWidget(titleLbl);

    auto* valLbl = new QLabel(QStringLiteral("0"), card);
    valLbl->setProperty("role", QStringLiteral("metricValue"));
    layout->addWidget(valLbl);

    *valueLabelOut = valLbl;
    return card;
}

} // namespace

AnalyticsWidget::AnalyticsWidget(MoodRepository* moodRepo,
                                 AchievementRepository* achievementRepo,
                                 StreakService* streakService,
                                 QWidget* parent)
    : QWidget(parent)
    , m_moodRepo(moodRepo)
    , m_achievementRepo(achievementRepo)
    , m_streakService(streakService)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scrollArea);

    auto* container = new QWidget(scrollArea);
    container->setObjectName(QStringLiteral("ScrollCanvas"));
    auto* root = new QVBoxLayout(container);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(18);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("Mood Analytics"), container);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLbl);

    auto* subLbl = new QLabel(tr("Visual summary of your mood distribution, 7-day valence trend, and streak consistency."), container);
    subLbl->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(subLbl);
    root->addLayout(headerCol);

    // 5 Streak Metrics (§4.5) — uniform equal stretch
    auto* metricsRow = new QHBoxLayout();
    metricsRow->setSpacing(14);
    metricsRow->addWidget(buildMetricCard(tr("Current Streak"), &m_currentStreakLbl, container), 1);
    metricsRow->addWidget(buildMetricCard(tr("Longest Streak"), &m_longestStreakLbl, container), 1);
    metricsRow->addWidget(buildMetricCard(tr("Total Entries"), &m_totalEntriesLbl, container), 1);
    metricsRow->addWidget(buildMetricCard(tr("Days Since First Entry"), &m_daysSinceFirstLbl, container), 1);
    metricsRow->addWidget(buildMetricCard(tr("Average Entries / Day"), &m_avgPerDayLbl, container), 1);
    root->addLayout(metricsRow);

    // Charts row
    auto* chartsRow = new QHBoxLayout();
    chartsRow->setSpacing(18);

    auto* pieCard = new QFrame(container);
    pieCard->setProperty("card", true);
    auto* pieLayout = new QVBoxLayout(pieCard);
    pieLayout->setContentsMargins(20, 18, 20, 18);
    pieLayout->setSpacing(10);
    auto* pieTitle = new QLabel(tr("Mood Distribution"), pieCard);
    pieTitle->setProperty("role", QStringLiteral("cardTitle"));
    pieLayout->addWidget(pieTitle);
    m_pieChart = new MoodPieChartWidget(pieCard);
    m_pieChart->setMinimumHeight(250);
    m_pieChart->setAccessibleName(tr("Mood distribution pie chart"));
    pieLayout->addWidget(m_pieChart, 1);
    chartsRow->addWidget(pieCard, 1);

    auto* trendCard = new QFrame(container);
    trendCard->setProperty("card", true);
    auto* trendLayout = new QVBoxLayout(trendCard);
    trendLayout->setContentsMargins(20, 18, 20, 18);
    trendLayout->setSpacing(10);
    auto* trendTitle = new QLabel(tr("7-Day Mood Trend"), trendCard);
    trendTitle->setProperty("role", QStringLiteral("cardTitle"));
    trendLayout->addWidget(trendTitle);
    m_trendChart = new MoodTrendChartWidget(trendCard);
    m_trendChart->setMinimumHeight(250);
    m_trendChart->setAccessibleName(tr("7-day mood valence trend chart"));
    trendLayout->addWidget(m_trendChart, 1);
    chartsRow->addWidget(trendCard, 1);

    root->addLayout(chartsRow);

    // Recent entries list
    auto* recentCard = new QFrame(container);
    recentCard->setProperty("card", true);
    auto* recentLayout = new QVBoxLayout(recentCard);
    recentLayout->setContentsMargins(20, 18, 20, 18);
    recentLayout->setSpacing(10);
    auto* recentTitle = new QLabel(tr("Recent Entries"), recentCard);
    recentTitle->setProperty("role", QStringLiteral("cardTitle"));
    recentLayout->addWidget(recentTitle);

    m_recentModel = new MoodListModel(m_moodRepo, this);
    m_recentList = new QListView(recentCard);
    m_recentList->setProperty("embedded", true);
    m_recentList->setModel(m_recentModel);
    m_recentList->setMinimumHeight(200);
    m_recentList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_recentList->setAccessibleName(tr("Recent mood entries"));
    recentLayout->addWidget(m_recentList);
    root->addWidget(recentCard, 1);

    scrollArea->setWidget(container);

    if (m_moodRepo) {
        connect(m_moodRepo, &MoodRepository::moodLogged, this, [this](const MoodEntry&) { refreshAnalytics(); });
        connect(m_moodRepo, &MoodRepository::moodsChanged, this, &AnalyticsWidget::refreshAnalytics);
    }
}

void AnalyticsWidget::refreshAnalytics()
{
    if (!m_moodRepo) {
        return;
    }

    const QVector<MoodEntry> entries = m_moodRepo->fetchAll();
    const StreakMetrics metrics = StreakService::calculateMetrics(entries, QDate::currentDate());

    m_currentStreakLbl->setText(tr("%1 d").arg(metrics.currentStreak));
    m_longestStreakLbl->setText(tr("%1 d").arg(metrics.longestStreak));
    m_totalEntriesLbl->setText(QString::number(metrics.totalEntries));
    m_daysSinceFirstLbl->setText(QString::number(metrics.daysSinceFirstEntry));
    m_avgPerDayLbl->setText(QString::number(metrics.averageEntriesPerDay, 'f', 2));

    m_pieChart->setDistribution(m_moodRepo->distributionByMoodKey());
    m_trendChart->setPoints(m_moodRepo->dailyAverageValence(QDate::currentDate(), 7));
    if (m_recentModel) {
        m_recentModel->reload();
    }
}

void AnalyticsWidget::clearForLock()
{
    m_currentStreakLbl->setText(QStringLiteral("0"));
    m_longestStreakLbl->setText(QStringLiteral("0"));
    m_totalEntriesLbl->setText(QStringLiteral("0"));
    m_daysSinceFirstLbl->setText(QStringLiteral("0"));
    m_avgPerDayLbl->setText(QStringLiteral("0.00"));
    m_pieChart->clearData();
    m_trendChart->clearData();
    if (m_recentModel) {
        m_recentModel->clearForLock();
    }
}

} // namespace moodboost
