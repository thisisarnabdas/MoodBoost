// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QPointF>
#include <QVector>
#include <QWidget>

namespace moodboost {

class MoodTrendChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit MoodTrendChartWidget(QWidget* parent = nullptr);

    void setPoints(const QVector<DailyValencePoint>& points);
    void clearData();

    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct PlottedNode {
        QPointF pos;
        int pointIndex = -1;
    };

    QVector<DailyValencePoint> m_points;
    QVector<PlottedNode> m_plottedNodes;
    int m_hoveredIndex = -1;
    int m_bestDayIndex = -1;
};

} // namespace moodboost
