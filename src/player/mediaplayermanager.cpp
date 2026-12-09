#include "mediaplayermanager.h"
#include "mediaservice.h"
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QMediaMetaData>
#include <QDebug>

MediaPlayerManager::MediaPlayerManager(QObject *parent)
    : QObject(parent)
{
    questerMediaServiceSetTarget(this); // Android media buttons -> this player
    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(this);
    m_player->setAudioOutput(m_audioOutput);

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
    m_player->play();
}

void MediaPlayerManager::pause()
{
    m_player->pause();
}

void MediaPlayerManager::stop()
{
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
    m_player->setPosition(position);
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
    Q_UNUSED(position);
    emit positionChanged();
}

void MediaPlayerManager::updateDuration(qint64 duration)
{
    Q_UNUSED(duration);
    emit durationChanged();
}

void MediaPlayerManager::handleError(QMediaPlayer::Error error, const QString &errorString)
{
    Q_UNUSED(error);
    emit errorOccurred(errorString);
}

void MediaPlayerManager::handleMediaStatusChanged(QMediaPlayer::MediaStatus status)
{
    if (status == QMediaPlayer::EndOfMedia) {
        emit aboutToFinish();
    }
}