// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/SplashWidget.h"

#include <QFont>
#include <QIcon>
#include <QVBoxLayout>

namespace moodboost {

SplashWidget::SplashWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(32, 32, 32, 32);
    root->addStretch(1);

    auto* centerBox = new QVBoxLayout();
    centerBox->setSpacing(14);
    centerBox->setAlignment(Qt::AlignCenter);

    auto* logoLabel = new QLabel(this);
    logoLabel->setAlignment(Qt::AlignCenter);
    logoLabel->setPixmap(QIcon(QStringLiteral(":/icons/app_logo.png")).pixmap(88, 88));
    logoLabel->setAccessibleName(tr("MoodBoost logo"));
    centerBox->addWidget(logoLabel);

    auto* titleLabel = new QLabel(tr("MoodBoost"), this);
    titleLabel->setAlignment(Qt::AlignCenter);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(24);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    centerBox->addWidget(titleLabel);

    auto* subtitleLabel = new QLabel(tr("Private, Encrypted Mood & Wellness Companion"), this);
    subtitleLabel->setAlignment(Qt::AlignCenter);
    centerBox->addWidget(subtitleLabel);

    m_statusLabel = new QLabel(tr("Verifying SQLCipher encryption..."), this);
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setAccessibleName(tr("Startup verification status"));
    centerBox->addWidget(m_statusLabel);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setFixedWidth(280);
    m_progress->setTextVisible(false);
    m_progress->setAccessibleName(tr("Startup verification progress"));
    centerBox->addWidget(m_progress, 0, Qt::AlignCenter);

    root->addLayout(centerBox);
    root->addStretch(1);
}

void SplashWidget::setStatusMessage(const QString& message)
{
    if (m_statusLabel) {
        m_statusLabel->setText(message);
    }
}

} // namespace moodboost
