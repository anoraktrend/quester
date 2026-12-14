#include "mediaplayermanager.h"
#include "mediaservice.h"
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QMediaMetaData>
#include <QMetaObject>
#include <QTimer>
#include <QDebug>

MediaPlayerManager::MediaPlayerManager(QObject *parent)
    : QObject(parent)
{
    questerMediaServiceSetTarget(this); // Android media buttons -> this player
    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(this);
    m_player->setAudioOutput(m_audioOutput);

    // Stall watchdog: a network stream can look "playing" while it delivers
    // nothing. If the position stops advancing, re-prepare the source.
    m_stallTimer = new QTimer(this);
    m_stallTimer->setInterval(kStallCheckIntervalMs);
    connect(m_stallTimer, &QTimer::timeout, this, [this]() {
        if (m_state != PlaybackState::Playing || !m_wantPlaying) {
            m_stallTimer->stop();
            return;
        }
        if (m_recovering || !m_progressClock.isValid())
            return;
        if (m_progressClock.elapsed() < kStallGraceMs)
            return;
        recoverStream(QStringLiteral("stalled"));
    });

    // Connect signals
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        updateState(state);
    });

    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        updatePosition(position);
    });

    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        updateDuration(duration);
    });

    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &errorString) {
        handleError(error, errorString);
    });

    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        handleMediaStatusChanged(status);
    });

    connect(m_player, &QMediaPlayer::metaDataChanged, this, [this]() {
        // Merge the file's own tags into the current metadata WITHOUT
        // clobbering what the queue manager provided (notably coverArtPath,
        // which drives the visualizer backdrop and MPRIS artUrl).
        const QMediaMetaData md = m_player->metaData();
        QVariantMap merged = m_currentMetadata;
        const QHash<QMediaMetaData::Key, QByteArray> fillKeys = {
            {QMediaMetaData::Title, "title"},
            {QMediaMetaData::ContributingArtist, "artist"},
            {QMediaMetaData::AlbumTitle, "album"},
            {QMediaMetaData::AlbumArtist, "albumArtist"},
        };
        bool changed = false;
        for (auto it = fillKeys.constBegin(); it != fillKeys.constEnd(); ++it) {
            const QString value = md.stringValue(it.key());
            const QString key = QString::fromUtf8(it.value());
            if (value.isEmpty())
                continue;
            if (!merged.contains(key) || merged.value(key).toString().isEmpty()) {
                merged[key] = value;
                changed = true;
            }
        }
        if (!changed)
            return;
        m_currentMetadata = merged;
        emit currentMetadataChanged();
    });

    // Set initial volume
    m_audioOutput->setVolume(m_volume);
}

MediaPlayerManager::~MediaPlayerManager() = default;

MediaPlayerManager::PlaybackState MediaPlayerManager::state() const
{
    return m_state;
}

qint64 MediaPlayerManager::position() const
{
    return m_player->position();
}

qint64 MediaPlayerManager::duration() const
{
    return m_player->duration();
}

qreal MediaPlayerManager::volume() const
{
    return m_volume;
}

bool MediaPlayerManager::muted() const
{
    return m_muted;
}

MediaPlayerManager::LoopMode MediaPlayerManager::loopMode() const
{
    return m_loopMode;
}

bool MediaPlayerManager::shuffle() const
{
    return m_shuffle;
}

QVariantMap MediaPlayerManager::currentMetadata() const
{
    return m_currentMetadata;
}

void MediaPlayerManager::play()
{
    m_wantPlaying = true;
#if defined(Q_OS_ANDROID)
    if (m_resumePosition >= 0) {
        // Android "pause" dropped the stream (see pause()); re-prepare it and
        // land back where the user left off. QMediaPlayer::play() re-runs
        // setMedia() when the backend is Stopped, and the pending position is
        // applied as a seek once the player reports Prepared.
        const qint64 position = m_resumePosition;
        m_resumePosition = -1;
        m_player->setPosition(position);
        m_player->play();
        m_watchPosition = position;
        m_progressClock.restart();
        return;
    }
#endif
    m_player->play();
    startStallWatch();
}

void MediaPlayerManager::pause()
{
#if defined(Q_OS_ANDROID)
    // Qt 6.11's Android backend implements pause() as a seek to the current
    // position followed by pause. On a streamed URL that seek restarts the
    // buffering machinery: BUFFERING_START latches the (now paused) pending
    // state, BUFFERING_END replays it, and the player pauses + seeks itself
    // ~9 times a second forever. The stream never resumes because every
    // play() is cancelled by the next replayed pause(). Dropping the stream
    // instead keeps the media session alive and makes resume deterministic.
    m_wantPlaying = false;
    m_userPaused = true;
    m_resumePosition = m_player->position();
    stopStallWatch();
    m_player->stop(); // updateState() keeps the published state at Paused
    m_state = PlaybackState::Paused;
    emit stateChanged();
    notifyMediaService();
#else
    m_wantPlaying = false;
    m_player->pause();
#endif
}

void MediaPlayerManager::stop()
{
    m_wantPlaying = false;
    m_userPaused = false;
    m_resumePosition = -1;
    stopStallWatch();
    m_player->stop();
}

void MediaPlayerManager::next()
{
    if (m_queueManager) {
        QMetaObject::invokeMethod(m_queueManager, "playNext");
    }
}

void MediaPlayerManager::previous()
{
    if (m_queueManager) {
        QMetaObject::invokeMethod(m_queueManager, "playPrevious");
    }
}

void MediaPlayerManager::seek(qint64 position)
{
#if defined(Q_OS_ANDROID)
    if (m_userPaused) {
        // The stream is already dropped while paused; remember the target
        // instead of seeking a stopped player (which Qt would replay as a
        // pending pause/seek pair).
        m_resumePosition = position;
        emit positionChanged();
        return;
    }
#endif
    m_player->setPosition(position);
    m_watchPosition = position;
    m_progressClock.restart();
}

void MediaPlayerManager::setVolume(qreal volume)
{
    m_volume = qBound<qreal>(0.0, volume, 1.0);
    m_audioOutput->setVolume(m_volume);
    emit volumeChanged();
}

void MediaPlayerManager::setMuted(bool muted)
{
    m_muted = muted;
    m_audioOutput->setMuted(muted);
    emit mutedChanged();
}

void MediaPlayerManager::setLoopMode(LoopMode mode)
{
    m_loopMode = mode;
    emit loopModeChanged();
}

void MediaPlayerManager::setShuffle(bool enabled)
{
    m_shuffle = enabled;
    emit shuffleChanged();
}

void MediaPlayerManager::setQueueManager(QObject *queueManager)
{
    m_queueManager = queueManager;
}

void MediaPlayerManager::setAudioOutputDevice(const QByteArray &deviceId)
{
    // Qt 6.6+ supports device selection
    // m_audioOutput->setDevice(QMediaDevices::AudioOutput(deviceId));
    Q_UNUSED(deviceId);
}

void MediaPlayerManager::setSource(const QUrl &url)
{
    // A new track owns its own resume point and recovery budget.
    m_userPaused = false;
    m_recovering = false;
    m_resumePosition = -1;
    m_recoveries = 0;
    m_player->setSource(url);
    // Makes the previously-declared signal live: consumers (tests, future
    // listeners) see the RESOLVED source after per-track playback resolution.
    emit currentMediaChanged(url, m_currentMetadata);
}

void MediaPlayerManager::setMetadata(const QVariantMap &metadata)
{
    if (m_currentMetadata == metadata)
        return;
    m_currentMetadata = metadata;
    emit currentMetadataChanged();
    notifyMediaService(); // keep the Android foreground-service notification in sync
}

void MediaPlayerManager::updateState(QMediaPlayer::PlaybackState state)
{
#if defined(Q_OS_ANDROID)
    if (state == QMediaPlayer::StoppedState) {
        if (m_userPaused) {
            // Android pause drops the stream; the user asked for Paused, and
            // publishing Stopped would tear down the foreground service.
            state = QMediaPlayer::PausedState;
        } else if (m_recovering) {
            return; // transient stop() inside a stream recovery
        }
    } else if (state == QMediaPlayer::PausedState && m_wantPlaying && !m_userPaused) {
        // The Android backend reports PausedState for every BUFFERING_START and
        // replays it on BUFFERING_END. While the user wants playback, that is a
        // stall, not a pause: passing it on would flap the transport button and
        // rebuild the media notification several times a second.
        return;
    }
#endif
    const PlaybackState previous = m_state;
    switch (state) {
    case QMediaPlayer::PlayingState:
        m_state = PlaybackState::Playing;
        break;
    case QMediaPlayer::PausedState:
        m_state = PlaybackState::Paused;
        break;
    case QMediaPlayer::StoppedState:
        m_state = PlaybackState::Stopped;
        break;
    }
    if (state == QMediaPlayer::PlayingState)
        startStallWatch();
    else
        stopStallWatch();
    if (previous == m_state)
        return;
    emit stateChanged();
    notifyMediaService();
}

void MediaPlayerManager::notifyMediaService()
{
    // Android only; no-op elsewhere. Foreground service keeps background
    // playback alive and shows lock-screen/notification controls.
    if (m_state == PlaybackState::Stopped) {
        questerMediaServiceStop();
        return;
    }
    questerMediaServiceUpdate(m_state == PlaybackState::Playing,
                              m_currentMetadata.value(QStringLiteral("title")).toString(),
                              m_currentMetadata.value(QStringLiteral("artist")).toString());
}

void MediaPlayerManager::updatePosition(qint64 position)
{
    noteProgress(position);
    emit positionChanged();
}

void MediaPlayerManager::updateDuration(qint64 duration)
{
    Q_UNUSED(duration);
    emit durationChanged();
}

void MediaPlayerManager::handleError(QMediaPlayer::Error error, const QString &errorString)
{
    // A dropped or timed-out network stream surfaces as an error. Recover
    // before telling the UI the track is dead.
    if (error == QMediaPlayer::NetworkError || error == QMediaPlayer::ResourceError) {
        if (recoverStream(QStringLiteral("error: %1").arg(errorString)))
            return;
    }
    emit errorOccurred(errorString);
}

void MediaPlayerManager::handleMediaStatusChanged(QMediaPlayer::MediaStatus status)
{
    if (status == QMediaPlayer::EndOfMedia) {
        emit aboutToFinish();
        return;
    }
    if (status == QMediaPlayer::InvalidMedia)
        recoverStream(QStringLiteral("invalid media"));
}

void MediaPlayerManager::startStallWatch()
{
    m_watchPosition = m_player->position();
    m_progressClock.start();
    if (!m_stallTimer->isActive())
        m_stallTimer->start();
}

void MediaPlayerManager::stopStallWatch()
{
    m_stallTimer->stop();
    m_progressClock.invalidate();
}

void MediaPlayerManager::noteProgress(qint64 position)
{
    if (position <= m_watchPosition)
        return;
    m_watchPosition = position;
    m_progressClock.restart();
    m_recoveries = 0;
}

QUrl MediaPlayerManager::resolvedSource() const
{
    // Ask the queue to re-resolve the current track: a stored Jellyfin item id
    // can go stale, and a library sync may have re-mapped the row since it was
    // enqueued. Fall back to whatever the player is holding.
    if (m_queueManager) {
        QUrl fresh;
        QMetaObject::invokeMethod(m_queueManager, "currentPlaybackUrl", Qt::DirectConnection,
                                  Q_RETURN_ARG(QUrl, fresh));
        if (fresh.isValid())
            return fresh;
    }
    return m_player->source();
}

bool MediaPlayerManager::recoverStream(const QString &reason)
{
    if (!m_wantPlaying || m_recovering)
        return false;
    const QUrl url = resolvedSource();
    if (!url.isValid()) {
        qWarning("QuesterPlayer: cannot recover stream (%s): no source", qUtf8Printable(reason));
        return false;
    }
    if (m_recoveries >= kMaxRecoveries) {
        qWarning("QuesterPlayer: giving up on stream recovery after %d attempts (%s)",
                 m_recoveries, qUtf8Printable(reason));
        return false;
    }

    const qint64 position = m_watchPosition;
    ++m_recoveries;
    qInfo("QuesterPlayer: recovering stream (%s) at %lld ms, attempt %d of %d",
          qUtf8Printable(reason), static_cast<long long>(position), m_recoveries, kMaxRecoveries);

    m_recovering = true;
    m_player->stop();
    if (url != m_player->source())
        m_player->setSource(url); // re-prepared immediately below
    // After stop() the backend is Stopped, so play() re-runs setMedia() and the
    // pending position is applied as a seek when it reports Prepared.
    m_player->setPosition(position);
    m_player->play();
    m_recovering = false;

    startStallWatch();
    m_watchPosition = position;
    m_progressClock.restart();
    return true;
}