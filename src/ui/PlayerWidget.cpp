// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PlayerWidget.h"

#include <QFont>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace moodboost {

PlayerWidget::PlayerWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(8);

    m_titleLabel = new QLabel(tr("Nothing playing"), this);
    QFont tf = m_titleLabel->font();
    tf.setBold(true);
    m_titleLabel->setFont(tf);
    m_titleLabel->setWordWrap(true);
    root->addWidget(m_titleLabel);

    m_videoWidget = new QVideoWidget(this);
    m_videoWidget->setMinimumHeight(220);
    m_videoWidget->hide();
    root->addWidget(m_videoWidget, 1);

    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 0);
    m_seekSlider->setAccessibleName(tr("Media seek slider"));
    root->addWidget(m_seekSlider);

    auto* controlsRow = new QHBoxLayout();
    controlsRow->setSpacing(8);

    m_playPauseBtn = new QPushButton(tr("Play"), this);
    m_playPauseBtn->setProperty("primary", true);
    m_playPauseBtn->setAccessibleName(tr("Play or pause media"));
    controlsRow->addWidget(m_playPauseBtn);

    m_timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    controlsRow->addWidget(m_timeLabel);

    controlsRow->addStretch(1);

    controlsRow->addWidget(new QLabel(tr("Volume:"), this));
    m_volumeSlider = new QSlider(Qt::Horizontal, this);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(75);
    m_volumeSlider->setFixedWidth(96);
    m_volumeSlider->setAccessibleName(tr("Media volume"));
    controlsRow->addWidget(m_volumeSlider);

    m_fullscreenBtn = new QPushButton(tr("Fullscreen"), this);
    m_fullscreenBtn->setAccessibleName(tr("Toggle fullscreen video"));
    m_fullscreenBtn->hide();
    controlsRow->addWidget(m_fullscreenBtn);

    root->addLayout(controlsRow);

    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(this);
    m_audioOutput->setVolume(0.75f);
    m_player->setAudioOutput(m_audioOutput);
    m_player->setVideoOutput(m_videoWidget);

    connect(m_playPauseBtn, &QPushButton::clicked, this, &PlayerWidget::togglePlayPause);
    connect(m_fullscreenBtn, &QPushButton::clicked, this, &PlayerWidget::toggleFullscreen);

    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_audioOutput) {
            m_audioOutput->setVolume(static_cast<float>(val) / 100.0f);
        }
    });

    connect(m_seekSlider, &QSlider::sliderMoved, this, [this](int pos) {
        if (m_player) {
            m_player->setPosition(static_cast<qint64>(pos));
        }
    });

    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        m_seekSlider->setRange(0, static_cast<int>(qMin<qint64>(duration, std::numeric_limits<int>::max())));
        m_timeLabel->setText(QStringLiteral("%1 / %2").arg(formatMs(m_player->position()), formatMs(duration)));
    });

    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 pos) {
        if (!m_seekSlider->isSliderDown()) {
            m_seekSlider->setValue(static_cast<int>(qMin<qint64>(pos, std::numeric_limits<int>::max())));
        }
        m_timeLabel->setText(QStringLiteral("%1 / %2").arg(formatMs(pos), formatMs(m_player->duration())));
    });

    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        m_playPauseBtn->setText(state == QMediaPlayer::PlayingState ? tr("Pause") : tr("Play"));
    });

    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadingMedia || status == QMediaPlayer::BufferingMedia) {
            if (!m_titleLabel->text().endsWith(tr(" (Buffering…)"))) {
                m_titleLabel->setText(m_titleLabel->text() + tr(" (Buffering…)"));
            }
        } else if (status == QMediaPlayer::BufferedMedia || status == QMediaPlayer::LoadedMedia) {
            QString t = m_titleLabel->text();
            t.remove(tr(" (Buffering…)"));
            m_titleLabel->setText(t);
        }
    });

    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& errStr) {
        if (!errStr.isEmpty()) {
            m_titleLabel->setText(tr("Playback error: %1").arg(errStr));
        }
    });

    connect(m_videoWidget, &QVideoWidget::fullScreenChanged, this, [this](bool fs) {
        m_fullscreenBtn->setText(fs ? tr("Exit Fullscreen") : tr("Fullscreen"));
    });
}

PlayerWidget::~PlayerWidget()
{
    stopAndClear();
}

void PlayerWidget::playStream(const QUrl& url, const QString& title, bool isVideo)
{
    if (!m_player || !url.isValid() || url.scheme() != QLatin1String("https")) {
        if (m_titleLabel) {
            m_titleLabel->setText(tr("Invalid media stream URL"));
        }
        return;
    }

    m_player->stop();
    m_isVideo = isVideo;
    m_titleLabel->setText(title.isEmpty() ? tr("Streaming media") : title);
    m_videoWidget->setVisible(isVideo);
    m_fullscreenBtn->setVisible(isVideo);
    if (!isVideo && m_videoWidget->isFullScreen()) {
        m_videoWidget->setFullScreen(false);
    }

    m_player->setSource(url);
    m_player->play();
}

void PlayerWidget::stopAndClear()
{
    if (m_videoWidget && m_videoWidget->isFullScreen()) {
        m_videoWidget->setFullScreen(false);
    }
    if (m_player) {
        m_player->stop();
        m_player->setSource(QUrl());
    }
    m_isVideo = false;
    if (m_videoWidget) {
        m_videoWidget->hide();
    }
    if (m_fullscreenBtn) {
        m_fullscreenBtn->hide();
    }
    if (m_titleLabel) {
        m_titleLabel->setText(tr("Nothing playing"));
    }
    if (m_timeLabel) {
        m_timeLabel->setText(QStringLiteral("00:00 / 00:00"));
    }
    if (m_seekSlider) {
        m_seekSlider->setRange(0, 0);
    }
}

void PlayerWidget::togglePlayPause()
{
    if (!m_player) {
        return;
    }
    if (m_player->playbackState() == QMediaPlayer::PlayingState) {
        m_player->pause();
    } else {
        m_player->play();
    }
}

void PlayerWidget::toggleFullscreen()
{
    if (!m_videoWidget || !m_isVideo) {
        return;
    }
    m_videoWidget->setFullScreen(!m_videoWidget->isFullScreen());
}

QString PlayerWidget::formatMs(qint64 ms)
{
    if (ms < 0) {
        ms = 0;
    }
    const qint64 totalSec = ms / 1000;
    const qint64 hours = totalSec / 3600;
    const qint64 mins = (totalSec % 3600) / 60;
    const qint64 secs = totalSec % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace moodboost
