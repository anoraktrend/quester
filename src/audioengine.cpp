// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "audioengine.h"

#include "coverartprovider.h"
#include "librarydatabase.h"

#include <QCoreApplication>
#include <QColor>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QDir>

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>

AudioEngine *AudioEngine::s_instance = nullptr;

AudioEngine::AudioEngine(QObject *parent)
    : QObject(parent)
    , m_bufferOutput(this)
    , m_player(this)
    , m_audioOutput(this)
    , m_visualizer(new Visualizer(this))
    , m_libraryDatabase(new LibraryDatabase(this))
{
    s_instance = this;
    m_player.setAudioOutput(&m_audioOutput);
    
    // Initialize the library database (inspired by Quester 1's cache)
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    m_libraryDatabase->initialize();
    // Qt's FFmpeg backend feeds decoded buffers to the buffer output while
    // QAudioOutput keeps rendering the sound; we tap them for the visualizer.
    m_player.setAudioBufferOutput(&m_bufferOutput);
    connect(&m_bufferOutput, &QAudioBufferOutput::audioBufferReceived,
            m_visualizer, &Visualizer::addBuffer);

    // Persistence: save settings changes after a short debounce, positions
    // periodically while playing, and everything once more on quit.
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1500);
    connect(&m_saveTimer, &QTimer::timeout, this, &AudioEngine::saveState);
    m_positionTimer.setInterval(5000);
    connect(&m_positionTimer, &QTimer::timeout, this, &AudioEngine::saveState);
    connect(this, &AudioEngine::stateChanged, this, [this]() {
        if (state() == PlaybackState::Stopped) {
            m_positionTimer.stop();
        } else {
            m_positionTimer.start();
        }
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
            this, &AudioEngine::saveState, Qt::DirectConnection);

    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState) {
        Q_EMIT stateChanged();
    });
    connect(&m_player, &QMediaPlayer::positionChanged, this, &AudioEngine::positionChanged);
    connect(&m_player, &QMediaPlayer::durationChanged, this, &AudioEngine::durationChanged);
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        // A restored session seeks to the saved position once the file is
        // loaded (a seek before that would be discarded).
        if ((status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia)
            && m_pendingRestorePosition > 0) {
            const qlonglong target = m_pendingRestorePosition;
            m_pendingRestorePosition = 0;
            m_player.setPosition(target);
            Q_EMIT sought(target);
            return;
        }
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

    connect(this, &AudioEngine::currentTrackChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::positionChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::volumeChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::mutedChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::shufflingChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::repeatModeChanged, this, &AudioEngine::scheduleStateSave);
    connect(this, &AudioEngine::currentTrackChanged, this, &AudioEngine::updateArtworkColors);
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
        connect(m_playlist, &QAbstractItemModel::rowsInserted, this, [this]() {
            m_playlistDirty = true;
            // Bulk library scans insert thousands of rows; persist once when
            // the scan settles instead of rewriting the settings each time.
            if (!m_playlist->scanning()) {
                scheduleStateSave();
            }
        });
        connect(m_playlist, &QAbstractItemModel::rowsRemoved, this, [this]() {
            m_playlistDirty = true;
            scheduleStateSave();
        });
        connect(m_playlist, &QAbstractItemModel::modelReset, this, [this]() {
            m_playlistDirty = true;
            scheduleStateSave();
        });
        connect(m_playlist, &PlaylistModel::scanningChanged, this, [this]() {
            if (!m_playlist->scanning() && m_playlistDirty) {
                scheduleStateSave();
            }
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

Visualizer *AudioEngine::visualizer() const
{
    return m_visualizer;
}

LibraryDatabase *AudioEngine::libraryDatabase() const
{
    return m_libraryDatabase;
}

void AudioEngine::loadLibraryFromDatabase()
{
    if (!m_libraryDatabase || !m_playlist) {
        return;
    }
    
    const auto tracks = m_libraryDatabase->getAllTracks();
    if (tracks.isEmpty()) {
        return;
    }
    
    QStringList paths;
    QStringList titles;
    QStringList artists;
    QStringList albums;
    QList<qlonglong> durations;
    
    paths.reserve(tracks.size());
    titles.reserve(tracks.size());
    artists.reserve(tracks.size());
    albums.reserve(tracks.size());
    durations.reserve(tracks.size());
    
    for (const auto &trackVar : tracks) {
        const QVariantMap track = trackVar.toMap();
        paths << track["path"].toString();
        titles << track["title"].toString();
        artists << track["artist"].toString();
        albums << track["album"].toString();
        durations << track["duration_ms"].toLongLong();
    }
    
    m_playlist->restoreSession(paths, titles, artists, albums, durations);
}

void AudioEngine::saveLibraryToDatabase()
{
    if (!m_libraryDatabase || !m_playlist) {
        return;
    }
    
    const auto tracks = m_playlist->getAllTracks();
    for (const auto &trackVar : tracks) {
        const QVariantMap track = trackVar.toMap();
        m_libraryDatabase->addTrack(track);
    }
}

QColor AudioEngine::artworkAccentColor() const
{
    return m_artworkAccentColor;
}

QColor AudioEngine::artworkDimColor() const
{
    return m_artworkDimColor;
}

void AudioEngine::updateArtworkColors()
{
    const Track *track = currentTrack();
    QImage artwork = track ? track->cover : QImage();
    if (artwork.isNull() && track && !track->artFileUrl.isEmpty()) {
        // Restored sessions keep covers on disk; load a copy for analysis.
        artwork = QImage(track->artFileUrl.toLocalFile());
    }

    if (artwork.isNull()) {
        if (m_artworkAccentColor.isValid() || m_artworkDimColor.isValid()) {
            m_artworkAccentColor = QColor();
            m_artworkDimColor = QColor();
            Q_EMIT artworkColorsChanged();
        }
        return;
    }

    // Quantize into hue buckets weighted by saturation*value and keep the
    // most vibrant one; the accent is the average color of that bucket.
    artwork = artwork.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    qreal bestScore = 0.0;
    QColor bestColor;
    qreal bucketHueSum[12] = {};
    qreal bucketSatSum[12] = {};
    qreal bucketValSum[12] = {};
    int bucketCount[12] = {};
    for (int y = 0; y < artwork.height(); ++y) {
        for (int x = 0; x < artwork.width(); ++x) {
            const QColor color = artwork.pixelColor(x, y);
            float hue = 0.0f;
            float saturation = 0.0f;
            float value = 0.0f;
            color.getHsvF(&hue, &saturation, &value);
            if (hue < 0.0) {
                continue; // achromatic pixel
            }
            const int bucket = qBound(0, int(hue * 12.0), 11);
            const qreal weight = saturation * value;
            if (weight <= 0.05) {
                continue;
            }
            bucketHueSum[bucket] += hue;
            bucketSatSum[bucket] += saturation;
            bucketValSum[bucket] += value;
            ++bucketCount[bucket];
            const qreal score = weight;
            if (score > bestScore) {
                bestScore = score;
                bestColor = color;
            }
        }
    }

    QColor accent;
    if (!bestColor.isValid()) {
        accent = QColor(); // monochrome artwork: no meaningful accent
    } else {
        // Average the winning bucket for a stable, representative color.
        const int bucket = qBound(0, int(bestColor.hueF() * 12.0), 11);
        if (bucketCount[bucket] > 0) {
            const qreal count = bucketCount[bucket];
            accent.setHsvF(bucketHueSum[bucket] / count,
                           qBound<qreal>(0.35, bucketSatSum[bucket] / count, 1.0),
                           qBound<qreal>(0.45, bucketValSum[bucket] / count, 1.0));
        } else {
            accent = bestColor;
        }
    }

    const QColor dim = accent.isValid() ? accent.darker(135) : QColor();
    if (accent != m_artworkAccentColor || dim != m_artworkDimColor) {
        m_artworkAccentColor = accent;
        m_artworkDimColor = dim;
        Q_EMIT artworkColorsChanged();
    }
}

void AudioEngine::scheduleStateSave()
{
    m_saveTimer.start();
}

void AudioEngine::saveState()
{
    // Library is saved to SQLite database; playback state goes to KConfig.
    if (m_playlistDirty && m_playlist) {
        m_libraryDatabase->saveLibraryToDatabase(m_playlist);
        m_playlistDirty = false;
    }
    
    auto config = KSharedConfig::openConfig("quester2rc");
    KConfigGroup playback(config, "Playback");
    playback.writeEntry("positionMs", m_player.position());
    playback.writeEntry("currentRow", m_currentIndex);
    playback.writeEntry("volume", m_audioOutput.volume());
    playback.writeEntry("muted", m_audioOutput.isMuted());
    playback.writeEntry("shuffling", m_shuffling);
    playback.writeEntry("repeatMode", static_cast<int>(m_repeatMode));
    config->sync();
}

void AudioEngine::restoreState()
{
    auto config = KSharedConfig::openConfig("quester2rc");
    KConfigGroup playback(config, "Playback");

    setVolume(playback.readEntry("volume", m_audioOutput.volume()));
    setMuted(playback.readEntry("muted", false));
    setShuffling(playback.readEntry("shuffling", false));
    const int repeatMode = playback.readEntry("repeatMode", 0);
    if (repeatMode >= 0 && repeatMode <= static_cast<int>(RepeatMode::All)) {
        setRepeatMode(static_cast<RepeatMode>(repeatMode));
    }

    // Load library from SQLite database
    loadLibraryFromDatabase();

    const int row = playback.readEntry("currentRow", -1);
    const qlonglong positionMs = playback.readEntry("positionMs", 0LL);
    const Track *track = m_playlist ? m_playlist->trackAt(row) : nullptr;
    if (!track) {
        return;
    }
    m_currentIndex = row;
    Q_EMIT currentIndexChanged();
    // Load the track without playing it; the saved position is applied as
    // soon as the media is loaded (see the mediaStatusChanged handler).
    m_player.setSource(track->url);
    m_pendingRestorePosition = qMax<qlonglong>(0, positionMs);
    Q_EMIT currentTrackChanged();
    Q_EMIT durationChanged();
}

#include "moc_audioengine.cpp"
