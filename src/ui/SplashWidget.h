// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QLabel>
#include <QProgressBar>
#include <QWidget>

namespace moodboost {

class SplashWidget : public QWidget {
    Q_OBJECT

public:
    explicit SplashWidget(QWidget* parent = nullptr);

    void setStatusMessage(const QString& message);

private:
    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progress = nullptr;
};

} // namespace moodboost
