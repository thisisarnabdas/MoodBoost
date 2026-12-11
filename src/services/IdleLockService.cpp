// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/IdleLockService.h"

#include <QApplication>
#include <QWidget>
#include <algorithm>

namespace moodboost {

IdleLockService::IdleLockService(QObject* parent)
    : QObject(parent) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        if (m_armed) {
            emit lockRequested();
        }
    });
}

void IdleLockService::setTimeoutMinutes(int minutes) {
    m_timeoutMinutes = std::clamp(minutes, 1, 60);
    if (m_armed) {
        resetIdleTimer();
    }
}

void IdleLockService::setArmed(bool armed) {
    if (m_armed == armed) {
        if (m_armed) {
            resetIdleTimer();
        }
        return;
    }

    m_armed = armed;
    if (m_armed) {
        if (qApp) {
            qApp->installEventFilter(this);
        }
        resetIdleTimer();
    } else {
        m_timer.stop();
        if (qApp) {
            qApp->removeEventFilter(this);
        }
    }
}

void IdleLockService::resetIdleTimer() {
    if (!m_armed) {
        return;
    }
    m_timer.start(m_timeoutMinutes * 60 * 1000);
}

bool IdleLockService::eventFilter(QObject* watched, QEvent* event) {
    if (!m_armed || !event) {
        return QObject::eventFilter(watched, event);
    }

    switch (event->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::TouchBegin:
        resetIdleTimer();
        break;
    case QEvent::WindowStateChange:
        if (m_lockOnMinimize) {
            if (auto* w = qobject_cast<QWidget*>(watched)) {
                if (w->isWindow() && w->isMinimized()) {
                    emit lockRequested();
                }
            }
        }
        break;
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

} // namespace moodboost
