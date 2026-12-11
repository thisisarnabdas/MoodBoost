// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QEvent>
#include <QObject>
#include <QTimer>

namespace moodboost {

class IdleLockService : public QObject {
    Q_OBJECT

public:
    explicit IdleLockService(QObject* parent = nullptr);

    void setTimeoutMinutes(int minutes); // clamped 1..60, default 5 (§2.6)
    int timeoutMinutes() const noexcept { return m_timeoutMinutes; }

    void setLockOnMinimize(bool enabled) noexcept { m_lockOnMinimize = enabled; }
    bool lockOnMinimize() const noexcept { return m_lockOnMinimize; }

    void setArmed(bool armed);
    bool isArmed() const noexcept { return m_armed; }

    void resetIdleTimer();

signals:
    void lockRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QTimer m_timer;
    int m_timeoutMinutes = 5;
    bool m_lockOnMinimize = false;
    bool m_armed = false;
};

} // namespace moodboost
