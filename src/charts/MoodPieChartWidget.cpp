// SPDX-License-Identifier: GPL-3.0-or-later
#include "charts/MoodPieChartWidget.h"

#include "core/Types.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QSizePolicy>
#include <QtMath>
#include <algorithm>

namespace moodboost {

namespace {

struct PieSlice {
    QString key;
    QString label;
    int count = 0;
    QColor color;
};

QColor contrastingLabelColor(const QColor& bg) {
    const double luma = 0.299 * bg.redF() + 0.587 * bg.greenF() + 0.114 * bg.blueF();
    return luma > 0.62 ? QColor(QStringLiteral("#0F172A")) : QColor(QStringLiteral("#FFFFFF"));
}

} // namespace

MoodPieChartWidget::MoodPieChartWidget(QWidget* parent)
    : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
}

void MoodPieChartWidget::setDistribution(const QMap<QString, int>& countsByMoodKey) {
    m_counts.clear();
    m_total = 0;
    for (auto it = countsByMoodKey.cbegin(); it != countsByMoodKey.cend(); ++it) {
        if (it.value() > 0) {
            m_counts.insert(it.key(), it.value());
            m_total += it.value();
        }
    }
    update();
}

void MoodPieChartWidget::clearData() {
    m_counts.clear();
    m_total = 0;
    update();
}

QColor MoodPieChartWidget::colorForMoodKey(const QString& moodKey) {
    const QString key = moodKey.trimmed().toLower();
    if (key == QLatin1String("happy"))    return QColor(QStringLiteral("#10B981"));
    if (key == QLatin1String("calm"))     return QColor(QStringLiteral("#14B8A6"));
    if (key == QLatin1String("grateful")) return QColor(QStringLiteral("#F59E0B"));
    if (key == QLatin1String("excited"))  return QColor(QStringLiteral("#EC4899"));
    if (key == QLatin1String("neutral"))  return QColor(QStringLiteral("#64748B"));
    if (key == QLatin1String("tired"))    return QColor(QStringLiteral("#8B5CF6"));
    if (key == QLatin1String("bored"))    return QColor(QStringLiteral("#94A3B8"));
    if (key == QLatin1String("sad"))      return QColor(QStringLiteral("#3B82F6"));
    if (key == QLatin1String("lonely"))   return QColor(QStringLiteral("#6366F1"));
    if (key == QLatin1String("anxious"))  return QColor(QStringLiteral("#F97316"));
    if (key == QLatin1String("stressed")) return QColor(QStringLiteral("#E11D48"));
    if (key == QLatin1String("angry"))    return QColor(QStringLiteral("#EF4444"));
    return QColor(QStringLiteral("#06B6D4"));
}

QSize MoodPieChartWidget::minimumSizeHint() const {
    return QSize(280, 200);
}

void MoodPieChartWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QColor textColor = palette().color(QPalette::WindowText);
    QColor mutedColor = textColor;
    mutedColor.setAlpha(140);

    if (m_total <= 0 || m_counts.isEmpty()) {
        const qreal ringSize = std::min(width(), height()) * 0.52;
        if (ringSize > 32.0) {
            const QRectF ringRect((width() - ringSize) * 0.5, (height() - ringSize) * 0.5, ringSize, ringSize);
            QColor ringColor = textColor;
            ringColor.setAlpha(35);
            painter.setPen(QPen(ringColor, 10.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(ringRect);
        }
        painter.setPen(mutedColor);
        painter.drawText(rect(), Qt::AlignCenter, tr("No mood entries yet"));
        return;
    }

    QVector<PieSlice> slices;
    slices.reserve(m_counts.size());
    for (auto it = m_counts.cbegin(); it != m_counts.cend(); ++it) {
        PieSlice slice;
        slice.key = it.key();
        if (const auto def = findMoodDefinition(slice.key)) {
            slice.label = def->label;
        } else {
            slice.label = slice.key;
        }
        slice.count = it.value();
        slice.color = colorForMoodKey(slice.key);
        slices.append(std::move(slice));
    }

    std::sort(slices.begin(), slices.end(), [](const PieSlice& a, const PieSlice& b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        return a.label < b.label;
    });

    const int pad = 12;
    const int donutAreaWidth = static_cast<int>(width() * 0.54);
    const int availW = std::max(40, donutAreaWidth - pad * 2);
    const int availH = std::max(40, height() - pad * 2);
    const qreal diameter = static_cast<qreal>(std::min(availW, availH));
    const qreal outerRadius = diameter * 0.5;
    const qreal innerRadius = outerRadius * 0.54;

    const QPointF center(pad + availW * 0.5, pad + availH * 0.5);
    const QRectF outerRect(center.x() - outerRadius, center.y() - outerRadius, diameter, diameter);
    const QRectF innerRect(center.x() - innerRadius, center.y() - innerRadius, innerRadius * 2.0, innerRadius * 2.0);

    const QColor separatorColor = palette().color(QPalette::Window);

    if (slices.size() == 1) {
        QPainterPath ringPath;
        ringPath.setFillRule(Qt::OddEvenFill);
        ringPath.addEllipse(outerRect);
        ringPath.addEllipse(innerRect);
        painter.setPen(Qt::NoPen);
        painter.setBrush(slices.first().color);
        painter.drawPath(ringPath);

        const qreal labelR = (outerRadius + innerRadius) * 0.5;
        const QPointF labelPos(center.x(), center.y() - labelR);
        QFont pctFont = font();
        pctFont.setBold(true);
        pctFont.setPointSizeF(std::max(7.5, pctFont.pointSizeF() * 0.85));
        painter.setFont(pctFont);
        painter.setPen(contrastingLabelColor(slices.first().color));
        painter.drawText(QRectF(labelPos.x() - 24, labelPos.y() - 10, 48, 20),
                         Qt::AlignCenter, QStringLiteral("100%"));
    } else {
        qreal startAngleDeg = 90.0;
        for (const PieSlice& slice : slices) {
            const qreal fraction = static_cast<qreal>(slice.count) / static_cast<qreal>(m_total);
            const qreal spanDeg = -fraction * 360.0; // clockwise

            QPainterPath path;
            path.arcMoveTo(outerRect, startAngleDeg);
            path.arcTo(outerRect, startAngleDeg, spanDeg);
            path.arcTo(innerRect, startAngleDeg + spanDeg, -spanDeg);
            path.closeSubpath();

            painter.setPen(QPen(separatorColor, 1.5));
            painter.setBrush(slice.color);
            painter.drawPath(path);

            if (fraction >= 0.08) {
                const qreal midDeg = startAngleDeg + spanDeg * 0.5;
                const qreal midRad = qDegreesToRadians(midDeg);
                const qreal midR = (outerRadius + innerRadius) * 0.5;
                const QPointF labelPt(center.x() + midR * std::cos(midRad),
                                      center.y() - midR * std::sin(midRad));

                QFont pctFont = font();
                pctFont.setBold(true);
                pctFont.setPointSizeF(std::max(7.5, pctFont.pointSizeF() * 0.85));
                painter.setFont(pctFont);
                painter.setPen(contrastingLabelColor(slice.color));
                const int pct = qRound(fraction * 100.0);
                painter.drawText(QRectF(labelPt.x() - 22, labelPt.y() - 10, 44, 20),
                                 Qt::AlignCenter, QStringLiteral("%1%").arg(pct));
            }

            startAngleDeg += spanDeg;
        }
    }

    // Center total count inside the donut hole.
    QFont countFont = font();
    countFont.setBold(true);
    countFont.setPointSizeF(std::max(12.0, countFont.pointSizeF() * 1.45));
    painter.setFont(countFont);
    painter.setPen(textColor);
    const QRectF countRect(center.x() - innerRadius, center.y() - innerRadius * 0.55,
                           innerRadius * 2.0, innerRadius * 0.7);
    painter.drawText(countRect, Qt::AlignHCenter | Qt::AlignBottom, QString::number(m_total));

    QFont subFont = font();
    subFont.setPointSizeF(std::max(7.5, subFont.pointSizeF() * 0.8));
    painter.setFont(subFont);
    painter.setPen(mutedColor);
    const QRectF subRect(center.x() - innerRadius, center.y() + 2.0,
                         innerRadius * 2.0, innerRadius * 0.5);
    painter.drawText(subRect, Qt::AlignHCenter | Qt::AlignTop,
                     m_total == 1 ? tr("entry") : tr("entries"));

    // Color legend on the right.
    const int legendX = donutAreaWidth + 6;
    const int legendW = std::max(40, width() - legendX - pad);
    const int legendTop = pad;
    const int legendAvailH = std::max(40, height() - pad * 2);

    QFont legendFont = font();
    legendFont.setPointSizeF(std::max(8.0, legendFont.pointSizeF() * 0.9));
    painter.setFont(legendFont);

    const int n = static_cast<int>(slices.size());
    const int rowH = std::clamp(legendAvailH / std::max(1, n), 16, 26);
    const int totalLegendH = n * rowH;
    int y = legendTop + std::max(0, (legendAvailH - totalLegendH) / 2);

    const QFontMetrics fm(legendFont);
    for (int i = 0; i < n; ++i) {
        if (y + rowH > height() - 4) {
            break;
        }
        const PieSlice& slice = slices[i];
        const int swatchSize = std::min(10, rowH - 6);
        const QRectF swatchRect(legendX, y + (rowH - swatchSize) * 0.5, swatchSize, swatchSize);
        painter.setPen(Qt::NoPen);
        painter.setBrush(slice.color);
        painter.drawRoundedRect(swatchRect, 3.0, 3.0);

        const int pct = qRound(100.0 * static_cast<double>(slice.count) / static_cast<double>(m_total));
        const QString text = QStringLiteral("%1 (%2%, %3)").arg(slice.label).arg(pct).arg(slice.count);
        const int textX = legendX + swatchSize + 8;
        const int textW = std::max(10, legendW - swatchSize - 8);
        const QString elided = fm.elidedText(text, Qt::ElideRight, textW);
        painter.setPen(textColor);
        painter.drawText(QRect(textX, y, textW, rowH), Qt::AlignVCenter | Qt::AlignLeft, elided);

        y += rowH;
    }
}

} // namespace moodboost
