#ifndef MEDIAPLAYERMANAGER_H
#define MEDIAPLAYERMANAGER_H

#include <QObject>
#include <QUrl>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QVariantMap>
#include <QElapsedTimer>
#include <QTimer>

class MediaPlayerManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(PlaybackState state READ state NOTIFY stateChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(LoopMode loopMode READ loopMode WRITE setLoopMode NOTIFY loopModeChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY shuffleChanged)
    Q_PROPERTY(QVariantMap currentMetadata READ currentMetadata NOTIFY currentMetadataChanged)

public:
    enum class PlaybackState {
        Stopped,
        Playing,
        Paused
    };
    Q_ENUM(PlaybackState)

    enum class LoopMode {
        Off,
        Queue,
        Track
    };
    Q_ENUM(LoopMode)

    explicit MediaPlayerManager(QObject *parent = nullptr);
    ~MediaPlayerManager() override;

    // State
    PlaybackState state() const;
    qint64 position() const;
    qint64 duration() const;
    qreal volume() const;
    bool muted() const;
    LoopMode loopMode() const;
    bool shuffle() const;
    QVariantMap currentMetadata() const;
    // What the player is holding right now, re-resolved through the queue: a stored
    // Jellyfin item id can go stale, and the source the listener hears is not always
    // the url a queue item carries.
    QUrl resolvedSource() const;

    // Playback control
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(qint64 position);
    Q_INVOKABLE void setVolume(qreal volume);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setLoopMode(LoopMode mode);
    Q_INVOKABLE void setShuffle(bool enabled);
    Q_INVOKABLE void setSource(const QUrl &url);
    Q_INVOKABLE void setMetadata(const QVariantMap &metadata);

    // Queue management (delegated to QueueManager)
    Q_INVOKABLE void setQueueManager(QObject *queueManager);

    // Audio output device
    Q_INVOKABLE void setAudioOutputDevice(const QByteArray &deviceId);

Q_SIGNALS:
    void stateChanged();
    void positionChanged();
    void durationChanged();
    void volumeChanged();
    void mutedChanged();
    void loopModeChanged();
    void shuffleChanged();
    void currentMetadataChanged();
    void currentMediaChanged(const QUrl &url, const QVariantMap &metadata);
    void errorOccurred(const QString &error);
    void aboutToFinish();

private:
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audioOutput = nullptr;
    QObject *m_queueManager = nullptr;

    PlaybackState m_state = PlaybackState::Stopped;
    qreal m_volume = 0.8;
    bool m_muted = false;
    LoopMode m_loopMode = LoopMode::Off;
    bool m_shuffle = false;
    QVariantMap m_currentMetadata;

    void updateState(QMediaPlayer::PlaybackState state);
    void updatePosition(qint64 position);
    void updateDuration(qint64 duration);
    void notifyMediaService();
    void handleError(QMediaPlayer::Error error, const QString &errorString);
    void handleMediaStatusChanged(QMediaPlayer::MediaStatus status);

    // Android keeps playback alive across pause by re-preparing the stream:
    // Qt 6.11's AndroidMediaPlayer backend turns pause() into a seek-to-current
    // position, which on a network stream re-triggers its buffering notifications
    // and replays pause() forever (the stream never resumes and the notification
    // flaps). See docs/superpowers/specs/2026-12-13-android-streaming-resume-design.md.
    qint64 m_resumePosition = -1;
    bool m_userPaused = false;
    bool m_wantPlaying = false;
    bool m_recovering = false;

    // Stall watchdog: "playing" is only real if the position keeps advancing.
    QTimer *m_stallTimer = nullptr;
    QElapsedTimer m_progressClock;
    qint64 m_watchPosition = 0;
    int m_recoveries = 0;

    void startStallWatch();
    void stopStallWatch();
    void noteProgress(qint64 position);
    bool recoverStream(const QString &reason);

    static constexpr int kStallCheckIntervalMs = 2000;
    static constexpr qint64 kStallGraceMs = 12000;
    static constexpr int kMaxRecoveries = 3;
};

#endif // MEDIAPLAYERMANAGER_H