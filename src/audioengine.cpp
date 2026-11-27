// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "audioengine.h"

#include "coverartprovider.h"

#include <QQmlEngine>
#include <QRandomGenerator>

AudioEngine *AudioEngine::s_instance = nullptr;

AudioEngine::AudioEngine(QObject *parent)
    : QObject(parent)
    , m_player(this)
    , m_audioOutput(this)
{
    s_instance = this;
    m_player.setAudioOutput(&m_audioOutput);

    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState) {
        Q_EMIT stateChanged();
    });
    connect(&m_player, &QMediaPlayer::positionChanged, this, &AudioEngine::positionChanged);
    connect(&m_player, &QMediaPlayer::durationChanged, this, &AudioEngine::durationChanged);
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status != QMediaPlayer::EndOfMedia) {
            return;
        }
        if (m_repeatMode == RepeatMode::One && m_currentIndex >= 0) {
            m_player.setPosition(0);
            m_player.play();
            Q_EMIT sought(0);
        } else {
            advance(true);
        }
    });
    connect(&m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error error, const QString &errorString) {
                qWarning() << "Playback error" << error << ":" << errorString;
            });
}

AudioEngine::~AudioEngine()
{
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

AudioEngine *AudioEngine::instance()
{
    return s_instance;
}

PlaylistModel *AudioEngine::playlist() const
{
    return m_playlist;
}

void AudioEngine::setPlaylist(PlaylistModel *playlist)
{
    if (m_playlist == playlist) {
        return;
    }
    m_playlist = playlist;

    if (m_playlist) {
        // Metadata of the current track may arrive after playback started
        // (the scanner fills rows in the background); keep the bindings fresh.
        connect(m_playlist, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles) {
                    if (m_currentIndex < topLeft.row() || m_currentIndex > bottomRight.row()) {
                        return;
                    }
                    const bool metadataRoles = roles.isEmpty()
                        || roles.contains(PlaylistModel::TitleRole)
                        || roles.contains(PlaylistModel::ArtistRole)
                        || roles.contains(PlaylistModel::AlbumRole)
                        || roles.contains(PlaylistModel::CoverUrlRole);
                    const bool durationRoles = roles.isEmpty()
                        || roles.contains(PlaylistModel::DurationRole);
                    if (metadataRoles) {
                        Q_EMIT currentTrackChanged();
                    }
                    if (durationRoles) {
                        Q_EMIT durationChanged();
                    }
                });
        connect(m_playlist, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                [this](const QModelIndex &parent, int first, int last) {
                    Q_UNUSED(parent)
                    if (m_currentIndex >= first && m_currentIndex <= last) {
                        m_player.stop();
                        m_player.setSource(QUrl());
                        m_currentIndex = -1;
                        Q_EMIT currentIndexChanged();
                        Q_EMIT currentTrackChanged();
                        Q_EMIT durationChanged();
                    } else if (m_currentIndex > last) {
                        m_currentIndex -= (last - first + 1);
                        Q_EMIT currentIndexChanged();
                    }
                });
        connect(m_playlist, &QAbstractItemModel::modelReset, this, [this]() {
            m_player.stop();
            m_player.setSource(QUrl());
            m_currentIndex = -1;
            Q_EMIT currentIndexChanged();
            Q_EMIT currentTrackChanged();
            Q_EMIT durationChanged();
        });

        // Serve embedded cover art to QML from the playlist model.
        if (auto *engine = qmlEngine(this); engine && !m_coverProviderRegistered) {
            m_coverProviderRegistered = true;
            engine->addImageProvider(QStringLiteral("covers"), new CoverArtProvider(m_playlist));
        }
    }

    Q_EMIT playlistChanged();
}

int AudioEngine::currentIndex() const
{
    return m_currentIndex;
}

bool AudioEngine::hasCurrent() const
{
    return currentTrack() != nullptr;
}

QString AudioEngine::title() const
{
    const Track *track = currentTrack();
    return track ? track->title : QString();
}

QString AudioEngine::artist() const
{
    const Track *track = currentTrack();
    return track ? track->artist : QString();
}

QString AudioEngine::album() const
{
    const Track *track = currentTrack();
    return track ? track->album : QString();
}

QUrl AudioEngine::currentCover() const
{
    const Track *track = currentTrack();
    return track ? track->coverUrl : QUrl();
}

qlonglong AudioEngine::position() const
{
    return m_player.position();
}

qlonglong AudioEngine::duration() const
{
    const qlonglong playerDuration = m_player.duration();
    if (playerDuration > 0) {
        return playerDuration;
    }
    const Track *track = currentTrack();
    return track ? track->durationMs : 0;
}

AudioEngine::PlaybackState AudioEngine::state() const
{
    switch (m_player.playbackState()) {
    case QMediaPlayer::PlayingState:
        return PlaybackState::Playing;
    case QMediaPlayer::PausedState:
        return PlaybackState::Paused;
    case QMediaPlayer::StoppedState:
        return PlaybackState::Stopped;
    }
    return PlaybackState::Stopped;
}

bool AudioEngine::shuffling() const
{
    return m_shuffling;
}

AudioEngine::RepeatMode AudioEngine::repeatMode() const
{
    return m_repeatMode;
}

qreal AudioEngine::volume() const
{
    return m_audioOutput.volume();
}

bool AudioEngine::muted() const
{
    return m_audioOutput.isMuted();
}

void AudioEngine::play(int row)
{
    if (!m_playlist || row < 0 || row >= m_playlist->count()) {
        return;
    }
    if (row == m_currentIndex && state() == PlaybackState::Playing) {
        // Clicking the running track restarts it.
        m_player.setPosition(0);
        m_player.play();
        Q_EMIT sought(0);
        return;
    }
    loadRow(row);
}

void AudioEngine::playPause()
{
    switch (state()) {
    case PlaybackState::Playing:
        pause();
        break;
    case PlaybackState::Paused:
        m_player.play();
        break;
    case PlaybackState::Stopped:
        if (m_currentIndex >= 0) {
            m_player.play();
        } else if (m_playlist && m_playlist->count() > 0) {
            loadRow(0);
        }
        break;
    }
}

void AudioEngine::pause()
{
    m_player.pause();
}

void AudioEngine::stop()
{
    m_player.stop();
}

void AudioEngine::next()
{
    advance(false);
}

void AudioEngine::previous()
{
    if (!m_playlist || m_playlist->count() == 0) {
        return;
    }
    if (m_currentIndex < 0) {
        loadRow(m_playlist->count() - 1);
        return;
    }
    // Restart the track first if it has been playing for a while.
    if (m_player.position() > 3000) {
        seek(0);
        return;
    }
    int target = m_currentIndex - 1;
    if (target < 0) {
        target = m_playlist->count() - 1;
    }
    loadRow(target);
}

void AudioEngine::seek(qlonglong positionMs)
{
    qlonglong target = qMax<qlonglong>(0, positionMs);
    const qlonglong max = duration();
    if (max > 0) {
        target = qMin(target, max);
    }
    m_player.setPosition(target);
    Q_EMIT sought(target);
}

void AudioEngine::setShuffling(bool shuffling)
{
    if (m_shuffling == shuffling) {
        return;
    }
    m_shuffling = shuffling;
    Q_EMIT shufflingChanged();
}

void AudioEngine::setRepeatMode(RepeatMode repeatMode)
{
    if (m_repeatMode == repeatMode) {
        return;
    }
    m_repeatMode = repeatMode;
    Q_EMIT repeatModeChanged();
}

void AudioEngine::setVolume(qreal volume)
{
    volume = qBound<qreal>(0.0, volume, 1.0);
    if (qFuzzyCompare(static_cast<qreal>(m_audioOutput.volume()), volume)) {
        return;
    }
    m_audioOutput.setVolume(volume);
    Q_EMIT volumeChanged();
}

void AudioEngine::setMuted(bool muted)
{
    if (m_audioOutput.isMuted() == muted) {
        return;
    }
    m_audioOutput.setMuted(muted);
    Q_EMIT mutedChanged();
}

void AudioEngine::loadRow(int row)
{
    const Track *track = m_playlist ? m_playlist->trackAt(row) : nullptr;
    if (!track) {
        return;
    }
    m_currentIndex = row;
    Q_EMIT currentIndexChanged();

    m_player.setSource(track->url);
    m_player.play();

    Q_EMIT currentTrackChanged();
    Q_EMIT durationChanged();
    Q_EMIT sought(0);
}

void AudioEngine::advance(bool automatic)
{
    if (!m_playlist || m_playlist->count() == 0) {
        stop();
        return;
    }
    const int count = m_playlist->count();
    int target;
    if (m_shuffling && count > 1) {
        do {
            target = static_cast<int>(QRandomGenerator::global()->bounded(count));
        } while (target == m_currentIndex);
    } else {
        target = m_currentIndex + 1;
        if (target >= count) {
            if (automatic && m_repeatMode == RepeatMode::None) {
                stop();
                return;
            }
            target = 0;
        }
    }
    loadRow(target);
}

const Track *AudioEngine::currentTrack() const
{
    if (!m_playlist || m_currentIndex < 0) {
        return nullptr;
    }
    return m_playlist->trackAt(m_currentIndex);
}

#include "moc_audioengine.cpp"
