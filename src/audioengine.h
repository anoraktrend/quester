// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QObject>
#include <QAudioBufferOutput>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>

#include "playlistmodel.h"
#include "visualizer.h"
#include "librarydatabase.h"

//! Playback engine wrapping QMediaPlayer + QAudioOutput.
//!
//! Owns the transport controls (play/pause/stop/next/previous/seek), the
//! shuffle and repeat modes, the volume, and exposes the metadata of the
//! current track to QML. It also registers the image://covers provider with
//! the QML engine as soon as a playlist is attached.
class AudioEngine : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    //! The playlist model backing playback; setting it wires up all signals.
    Q_PROPERTY(PlaylistModel *playlist READ playlist WRITE setPlaylist NOTIFY playlistChanged)
    //! Index of the current track, or -1 when nothing is loaded.
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)
    //! True when a track is loaded.
    Q_PROPERTY(bool hasCurrent READ hasCurrent NOTIFY currentIndexChanged)
    Q_PROPERTY(QString title READ title NOTIFY currentTrackChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY currentTrackChanged)
    Q_PROPERTY(QString album READ album NOTIFY currentTrackChanged)
    //! image://covers URL of the current track's artwork (may be empty).
    Q_PROPERTY(QUrl currentCover READ currentCover NOTIFY currentTrackChanged)
    Q_PROPERTY(qlonglong position READ position NOTIFY positionChanged)
    Q_PROPERTY(qlonglong duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(PlaybackState state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool shuffling READ shuffling WRITE setShuffling NOTIFY shufflingChanged)
    Q_PROPERTY(RepeatMode repeatMode READ repeatMode WRITE setRepeatMode NOTIFY repeatModeChanged)
    //! Linear volume in the range [0, 1].
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    //! Real-time spectrum data for the Now Playing visualizer.
    Q_PROPERTY(Visualizer *visualizer READ visualizer CONSTANT)
    //! Accent color extracted from the current track's artwork (invalid when
    //! no artwork is available; QML falls back to the theme highlight).
    Q_PROPERTY(QColor artworkAccentColor READ artworkAccentColor NOTIFY artworkColorsChanged)
    //! Darker companion of artworkAccentColor for gradients.
    Q_PROPERTY(QColor artworkDimColor READ artworkDimColor NOTIFY artworkColorsChanged)
    //! Library database for persistent storage (inspired by Quester 1's cache).
    Q_PROPERTY(LibraryDatabase *libraryDatabase READ libraryDatabase CONSTANT)

public:
    enum class PlaybackState { Stopped, Playing, Paused };
    Q_ENUM(PlaybackState)
    enum class RepeatMode { None, One, All };
    Q_ENUM(RepeatMode)

    explicit AudioEngine(QObject *parent = nullptr);
    ~AudioEngine() override;

    //! Instance of the engine created by the QML scene, or nullptr.
    static AudioEngine *instance();

    PlaylistModel *playlist() const;
    void setPlaylist(PlaylistModel *playlist);

    int currentIndex() const;
    bool hasCurrent() const;
    QString title() const;
    QString artist() const;
    QString album() const;
    QUrl currentCover() const;
    qlonglong position() const;
    qlonglong duration() const;
    PlaybackState state() const;
    bool shuffling() const;
    void setShuffling(bool shuffling);
    RepeatMode repeatMode() const;
    void setRepeatMode(RepeatMode repeatMode);
    qreal volume() const;
    void setVolume(qreal volume);
    bool muted() const;
    void setMuted(bool muted);

    //! The currently loaded track, or nullptr.
    const Track *currentTrack() const;

    //! Starts playback of the track at \p row (restarts it if already playing).
    Q_INVOKABLE void play(int row);
    Q_INVOKABLE void playPause();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    //! Seeks to \p positionMs, clamped to the current track's duration.
    Q_INVOKABLE void seek(qlonglong positionMs);

    //! Persists the playlist, playback state, and settings (QSettings).
    Q_INVOKABLE void saveState();
    //! Restores the last session: playlist, current track, position, volume.
    Q_INVOKABLE void restoreState();

Q_SIGNALS:
    void playlistChanged();
    void currentIndexChanged();
    void currentTrackChanged();
    void positionChanged();
    void durationChanged();
    void stateChanged();
    void shufflingChanged();
    void repeatModeChanged();
    void volumeChanged();
    void mutedChanged();
    void artworkColorsChanged();
    //! Emitted whenever playback jumps (explicit seek or track change).
    //! Used by the MPRIS service for its Seeked signal.
    void sought(qlonglong positionMs);

private:
    void loadRow(int row);
    void advance(bool automatic);
    Visualizer *visualizer() const;
    LibraryDatabase *libraryDatabase() const;
    void scheduleStateSave();
    void updateArtworkColors();

public:
    QColor artworkAccentColor() const;
    QColor artworkDimColor() const;

private:

    // NOTE: m_bufferOutput must be declared before m_player: QMediaPlayer
    // keeps a pointer to it and members are destroyed in reverse order.
    QAudioBufferOutput m_bufferOutput;
    QMediaPlayer m_player;
    QAudioOutput m_audioOutput;
    Visualizer *m_visualizer = nullptr;
    LibraryDatabase *m_libraryDatabase = nullptr;
    PlaylistModel *m_playlist = nullptr;
    int m_currentIndex = -1;
    bool m_shuffling = false;
    RepeatMode m_repeatMode = RepeatMode::None;
    bool m_coverProviderRegistered = false;
    bool m_playlistDirty = false;
    qlonglong m_pendingRestorePosition = 0;
    QTimer m_saveTimer;      //!< debounced save of settings changes
    QTimer m_positionTimer;  //!< periodic position persistence while playing
    QColor m_artworkAccentColor;
    QColor m_artworkDimColor;

    static AudioEngine *s_instance;
};
