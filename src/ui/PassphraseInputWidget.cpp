// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PassphraseInputWidget.h"

#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPixmap>

namespace moodboost {

namespace {

/// Renders a crisp KeePassXC-style eye / eye-slashed glyph directly via QPainter
/// so it stays razor-sharp at any DPI and theme without needing Qt6Svg plugins.
QIcon makeKeePassEyeIcon(bool revealed, const QColor& strokeColor)
{
    QIcon icon;
    for (int dpr : {1, 2}) {
        const int sz = 18 * dpr;
        QPixmap pm(sz, sz);
        pm.setDevicePixelRatio(static_cast<qreal>(dpr));
        pm.fill(Qt::transparent);

        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);

        QPen pen(strokeColor, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Almond eye contour
        QPainterPath eye;
        eye.moveTo(1.8, 9.0);
        eye.cubicTo(4.6, 4.3, 13.4, 4.3, 16.2, 9.0);
        eye.cubicTo(13.4, 13.7, 4.6, 13.7, 1.8, 9.0);
        p.drawPath(eye);

        // Pupil circle
        p.drawEllipse(QPointF(9.0, 9.0), 2.5, 2.5);

        // Diagonal slash when password is hidden (matches KeePassXC's closed-eye icon)
        if (!revealed) {
            p.drawLine(QPointF(3.0, 3.2), QPointF(15.0, 14.8));
        }

        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

} // namespace

PassphraseInputWidget::PassphraseInputWidget(const QString& placeholder, QWidget* parent)
    : QWidget(parent)
    , m_placeholder(placeholder)
{
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    rebuildLineEdit();
}

void PassphraseInputWidget::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event && (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange ||
                  event->type() == QEvent::StyleChange)) {
        updateToggleIcon();
    }
}

void PassphraseInputWidget::updateToggleIcon()
{
    if (!m_toggleAction) {
        return;
    }
    const QColor color = m_lineEdit ? m_lineEdit->palette().color(QPalette::Text)
                                    : palette().color(QPalette::Text);
    m_toggleAction->setIcon(makeKeePassEyeIcon(m_revealed, color));
    m_toggleAction->setText(m_revealed ? tr("Hide passphrase") : tr("Show passphrase"));
    m_toggleAction->setToolTip(m_toggleAction->text());
}

void PassphraseInputWidget::rebuildLineEdit()
{
    if (m_lineEdit) {
        m_layout->removeWidget(m_lineEdit);
        m_lineEdit->blockSignals(true);
        m_lineEdit->clear();
        m_toggleAction = nullptr;
        delete m_lineEdit;
        m_lineEdit = nullptr;
    }

    m_lineEdit = new QLineEdit(this);
    m_lineEdit->setMinimumHeight(34);
    m_lineEdit->setPlaceholderText(m_placeholder);
    m_lineEdit->setEchoMode(m_revealed ? QLineEdit::Normal : QLineEdit::Password);
    m_lineEdit->setAccessibleName(m_placeholder.isEmpty() ? tr("Passphrase input") : m_placeholder);

    m_toggleAction = new QAction(m_lineEdit);
    updateToggleIcon();
    m_lineEdit->addAction(m_toggleAction, QLineEdit::TrailingPosition);

    connect(m_toggleAction, &QAction::triggered, this, [this]() {
        m_revealed = !m_revealed;
        if (m_lineEdit) {
            m_lineEdit->setEchoMode(m_revealed ? QLineEdit::Normal : QLineEdit::Password);
        }
        updateToggleIcon();
    });

    connect(m_lineEdit, &QLineEdit::textChanged, this, &PassphraseInputWidget::textChanged);
    // Queued so slots calling extractPassphraseAndReset() can safely delete m_lineEdit after keyPressEvent unwinds.
    connect(m_lineEdit, &QLineEdit::returnPressed, this, &PassphraseInputWidget::returnPressed, Qt::QueuedConnection);

    m_layout->addWidget(m_lineEdit);
    setFocusProxy(m_lineEdit);
}

QString PassphraseInputWidget::currentText() const
{
    return m_lineEdit ? m_lineEdit->text() : QString();
}

bool PassphraseInputWidget::isEmpty() const
{
    return !m_lineEdit || m_lineEdit->text().isEmpty();
}

void PassphraseInputWidget::setPlaceholderText(const QString& text)
{
    m_placeholder = text;
    if (m_lineEdit) {
        m_lineEdit->setPlaceholderText(text);
        m_lineEdit->setAccessibleName(text.isEmpty() ? tr("Passphrase input") : text);
    }
}

void PassphraseInputWidget::setFocusToInput()
{
    if (m_lineEdit) {
        m_lineEdit->setFocus();
    }
}

SecureByteBuffer PassphraseInputWidget::extractPassphraseAndReset()
{
    QString tmp = m_lineEdit ? m_lineEdit->text() : QString();
    SecureByteBuffer buf = secureFromQStringAndClear(tmp);
    rebuildLineEdit();
    return buf;
}

void PassphraseInputWidget::resetAndScrub()
{
    if (m_lineEdit) {
        QString tmp = m_lineEdit->text();
        (void)secureFromQStringAndClear(tmp);
    }
    rebuildLineEdit();
}

} // namespace moodboost
