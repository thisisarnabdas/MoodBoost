// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAudioOutput>
#include <QLabel>
#include <QMediaPlayer>
#include <QPushButton>
#include <QSlider>
#include <QUrl>
#include <QVideoWidget>
#include <QWidget>

namespace moodboost {

class PlayerWidget : public QWidget {
    Q_OBJECT

public:
    explicit PlayerWidget(QWidget* parent = nullptr);
    ~PlayerWidget() override;

    /// Streams media directly from `url` without writing to disk (§2.8, §4.6).
    /// Hides video area automatically when `isVideo` is false.
    void playStream(const QUrl& url, const QString& title, bool isVideo);

    /// Stops playback immediately and clears media source (called on vault lock §2.6).
    void stopAndClear();

private slots:
    void togglePlayPause();
    void toggleFullscreen();

private:
    static QString formatMs(qint64 ms);

    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_audioOutput = nullptr;
    QVideoWidget* m_videoWidget = nullptr;

    QLabel* m_titleLabel = nullptr;
    QLabel* m_timeLabel = nullptr;
    QPushButton* m_playPauseBtn = nullptr;
    QSlider* m_seekSlider = nullptr;
    QSlider* m_volumeSlider = nullptr;
    QPushButton* m_fullscreenBtn = nullptr;
    bool m_isVideo = false;
};

} // namespace moodboost
