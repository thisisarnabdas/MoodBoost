// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QMap>
#include <QString>
#include <QWidget>

namespace moodboost {

class MoodPieChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit MoodPieChartWidget(QWidget* parent = nullptr);

    void setDistribution(const QMap<QString, int>& countsByMoodKey);
    void clearData();

    static QColor colorForMoodKey(const QString& moodKey);

    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QMap<QString, int> m_counts;
    int m_total = 0;
};

} // namespace moodboost
