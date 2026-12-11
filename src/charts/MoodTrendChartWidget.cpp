// SPDX-License-Identifier: GPL-3.0-or-later
#include "charts/MoodTrendChartWidget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSizePolicy>
#include <QToolTip>
#include <QtMath>
#include <algorithm>
#include <limits>

namespace moodboost {

namespace {

constexpr double kMinValence = -2.0;
constexpr double kMaxValence = 2.0;
constexpr double kHitRadiusPx = 16.0;

QString valenceAxisLabel(int v) {
    if (v > 0) {
        return QStringLiteral("+%1").arg(v);
    }
    return QString::number(v);
}

} // namespace

MoodTrendChartWidget::MoodTrendChartWidget(QWidget* parent)
    : QWidget(parent) {
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
}

void MoodTrendChartWidget::setPoints(const QVector<DailyValencePoint>& points) {
    m_points = points;
    m_hoveredIndex = -1;
    m_bestDayIndex = -1;

    double bestVal = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < m_points.size(); ++i) {
        if (m_points[i].hasEntries && m_points[i].averageValence > bestVal) {
            bestVal = m_points[i].averageValence;
            m_bestDayIndex = i;
        }
    }

    update();
}

void MoodTrendChartWidget::clearData() {
    m_points.clear();
    m_plottedNodes.clear();
    m_hoveredIndex = -1;
    m_bestDayIndex = -1;
    update();
}

QSize MoodTrendChartWidget::minimumSizeHint() const {
    return QSize(320, 200);
}

void MoodTrendChartWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    m_plottedNodes.clear();

    const QColor textColor = palette().color(QPalette::WindowText);
    QColor mutedColor = textColor;
    mutedColor.setAlpha(145);

    bool anyEntries = false;
    for (const DailyValencePoint& pt : m_points) {
        if (pt.hasEntries) {
            anyEntries = true;
            break;
        }
    }

    if (m_points.isEmpty() || !anyEntries) {
        painter.setPen(mutedColor);
        painter.drawText(rect(), Qt::AlignCenter, tr("No mood entries in this period"));
        return;
    }

    const qreal leftMargin = 42.0;
    const qreal rightMargin = 20.0;
    const qreal topMargin = 18.0;
    const qreal bottomMargin = 32.0;

    const QRectF plotRect(leftMargin, topMargin,
                          width() - leftMargin - rightMargin,
                          height() - topMargin - bottomMargin);
    if (plotRect.width() < 24.0 || plotRect.height() < 24.0) {
        return;
    }

    auto yForValence = [&plotRect](double valence) -> qreal {
        const double clamped = std::clamp(valence, kMinValence, kMaxValence);
        const double norm = (clamped - kMinValence) / (kMaxValence - kMinValence);
        return plotRect.bottom() - norm * plotRect.height();
    };

    QFont axisFont = font();
    axisFont.setPointSizeF(std::max(7.5, axisFont.pointSizeF() * 0.85));
    painter.setFont(axisFont);

    // Draw horizontal gridlines and valence labels (-2 to +2).
    for (int v = -2; v <= 2; ++v) {
        const qreal y = yForValence(static_cast<double>(v));
        QColor gridColor = textColor;
        gridColor.setAlpha(v == 0 ? 75 : 30);
        painter.setPen(QPen(gridColor, v == 0 ? 1.2 : 1.0,
                            v == 0 ? Qt::SolidLine : Qt::DashLine));
        painter.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));

        painter.setPen(mutedColor);
        painter.drawText(QRectF(4.0, y - 10.0, leftMargin - 10.0, 20.0),
                         Qt::AlignRight | Qt::AlignVCenter, valenceAxisLabel(v));
    }

    const int n = static_cast<int>(m_points.size());
    for (int i = 0; i < n; ++i) {
        const DailyValencePoint& pt = m_points[i];
        const qreal x = (n == 1)
                            ? plotRect.center().x()
                            : plotRect.left() + (static_cast<qreal>(i) / static_cast<qreal>(n - 1)) * plotRect.width();

        // X-axis date label.
        const QString dateLabel = pt.date.isValid() ? pt.date.toString(QStringLiteral("MMM d")) : QString();
        painter.setPen(mutedColor);
        painter.drawText(QRectF(x - 28.0, plotRect.bottom() + 6.0, 56.0, 20.0),
                         Qt::AlignCenter, dateLabel);

        if (pt.hasEntries) {
            m_plottedNodes.append(PlottedNode{QPointF(x, yForValence(pt.averageValence)), i});
        }
    }

    const QColor lineColor = palette().color(QPalette::Highlight);
    const QColor bestRingColor(QStringLiteral("#E6A23C"));

    // Draw Catmull-Rom splines converted to cubic Bezier curves across contiguous runs with entries.
    int runStart = 0;
    while (runStart < n) {
        while (runStart < n && !m_points[runStart].hasEntries) {
            ++runStart;
        }
        if (runStart >= n) {
            break;
        }
        int runEnd = runStart;
        while (runEnd + 1 < n && m_points[runEnd + 1].hasEntries) {
            ++runEnd;
        }

        const int runLen = runEnd - runStart + 1;
        if (runLen >= 2) {
            QVector<QPointF> runPts;
            runPts.reserve(runLen);
            for (int idx = runStart; idx <= runEnd; ++idx) {
                const qreal x = (n == 1)
                                    ? plotRect.center().x()
                                    : plotRect.left() + (static_cast<qreal>(idx) / static_cast<qreal>(n - 1)) * plotRect.width();
                runPts.append(QPointF(x, yForValence(m_points[idx].averageValence)));
            }

            QPainterPath path(runPts.first());
            for (int j = 0; j < runLen - 1; ++j) {
                const QPointF& p0 = (j == 0) ? runPts[0] : runPts[j - 1];
                const QPointF& p1 = runPts[j];
                const QPointF& p2 = runPts[j + 1];
                const QPointF& p3 = (j + 2 < runLen) ? runPts[j + 2] : runPts[runLen - 1];

                QPointF c1 = p1 + (p2 - p0) / 6.0;
                QPointF c2 = p2 - (p3 - p1) / 6.0;
                c1.setY(std::clamp(c1.y(), plotRect.top(), plotRect.bottom()));
                c2.setY(std::clamp(c2.y(), plotRect.top(), plotRect.bottom()));

                path.cubicTo(c1, c2, p2);
            }

            QPen splinePen(lineColor, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(splinePen);
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }

        runStart = runEnd + 1;
    }

    // Draw nodes, hover halo, and best-day highlight ring.
    const QColor surfaceColor = palette().color(QPalette::Window);
    for (const PlottedNode& node : m_plottedNodes) {
        if (node.pointIndex == m_hoveredIndex) {
            QColor halo = lineColor;
            halo.setAlpha(65);
            painter.setPen(Qt::NoPen);
            painter.setBrush(halo);
            painter.drawEllipse(node.pos, 10.5, 10.5);
        }

        if (node.pointIndex == m_bestDayIndex) {
            painter.setPen(QPen(bestRingColor, 2.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(node.pos, 8.0, 8.0);
        }

        const QColor dotFill = (node.pointIndex == m_bestDayIndex) ? bestRingColor : lineColor;
        painter.setPen(QPen(surfaceColor, 1.5));
        painter.setBrush(dotFill);
        painter.drawEllipse(node.pos, 4.5, 4.5);
    }
}

void MoodTrendChartWidget::mouseMoveEvent(QMouseEvent* event) {
    const QPointF cursor = event->position();
    int closestPointIndex = -1;
    double closestDistSq = kHitRadiusPx * kHitRadiusPx;

    for (const PlottedNode& node : m_plottedNodes) {
        const double dx = cursor.x() - node.pos.x();
        const double dy = cursor.y() - node.pos.y();
        const double distSq = dx * dx + dy * dy;
        if (distSq <= closestDistSq) {
            closestDistSq = distSq;
            closestPointIndex = node.pointIndex;
        }
    }

    if (closestPointIndex != m_hoveredIndex) {
        m_hoveredIndex = closestPointIndex;
        update();
    }

    if (closestPointIndex >= 0 && closestPointIndex < m_points.size()) {
        const DailyValencePoint& pt = m_points.at(closestPointIndex);
        const QString tip = tr("%1\nAvg valence: %2\nEntries: %3")
                                .arg(pt.date.toString(QStringLiteral("ddd, MMM d")),
                                     QString::number(pt.averageValence, 'f', 2),
                                     QString::number(pt.entryCount));
        QToolTip::showText(event->globalPosition().toPoint(), tip, this);
    } else {
        QToolTip::hideText();
    }

    QWidget::mouseMoveEvent(event);
}

void MoodTrendChartWidget::leaveEvent(QEvent* event) {
    if (m_hoveredIndex != -1) {
        m_hoveredIndex = -1;
        update();
    }
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

} // namespace moodboost
