// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QObject>
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QStringList>
#include <QVariantMap>

class AudioEngine;
class MprisPlayerAdaptor;
class PlaylistModel;
class QQuickWindow;

//! Registers an org.mpris.MediaPlayer2 service on the session bus so Plasma
//! (the media controller applet, keyboard media keys, ...) can control
//! Quester 2 and display the current track.
class MprisService : public QObject
{
    Q_OBJECT
public:
    MprisService(QQuickWindow *window, AudioEngine *engine, PlaylistModel *model,
                 QObject *parent = nullptr);

    //! Registers bus name and object. Returns false when another instance
    //! already owns the MPRIS name.
    bool registerOnBus();

    QQuickWindow *window() const;
    AudioEngine *engine() const;
    PlaylistModel *model() const;

    // Values shared with the adaptors below.
    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString &loopStatus);
    QVariantMap metadata() const;
    QDBusObjectPath currentTrackPath() const;

private:
    void emitPropertiesChanged(const QVariantMap &changedProperties);

    QQuickWindow *m_window = nullptr;
    AudioEngine *m_engine = nullptr;
    PlaylistModel *m_model = nullptr;
    MprisPlayerAdaptor *m_playerAdaptor = nullptr;
    bool m_registered = false;
};

//! The org.mpris.MediaPlayer2 root interface.
class MprisRootAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")

    Q_PROPERTY(bool CanQuit READ canQuit CONSTANT)
    Q_PROPERTY(bool CanRaise READ canRaise CONSTANT)
    Q_PROPERTY(bool HasTrackList READ hasTrackList CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes CONSTANT)

public:
    explicit MprisRootAdaptor(MprisService *service);

public Q_SLOTS:
    Q_NOREPLY void Raise();
    Q_NOREPLY void Quit();

    // Property getters (public so the service can reuse them).
    bool canQuit() const;
    bool canRaise() const;
    bool hasTrackList() const;
    QString identity() const;
    QString desktopEntry() const;
    QStringList supportedUriSchemes() const;
    QStringList supportedMimeTypes() const;

private:
    MprisService *m_service = nullptr;
};

//! The org.mpris.MediaPlayer2.Player interface.
class MprisPlayerAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")

    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ minimumRate CONSTANT)
    Q_PROPERTY(double MaximumRate READ maximumRate CONSTANT)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(bool CanControl READ canControl CONSTANT)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)

public:
    explicit MprisPlayerAdaptor(MprisService *service);

Q_SIGNALS:
    //! Position changed because of a seek or a track change (microseconds).
    void Seeked(qlonglong positionUs);

public Q_SLOTS:
    void Play();
    void Pause();
    void PlayPause();
    void Stop();
    void Next();
    void Previous();
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath &trackId, qlonglong positionUs);
    void OpenUri(const QString &uri);

    // Property getters/setters (public so the service can reuse them).
    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString &loopStatus);
    bool shuffle() const;
    void setShuffle(bool shuffle);
    double volume() const;
    void setVolume(double volume);
    qlonglong position() const;
    double rate() const;
    void setRate(double rate);
    double minimumRate() const;
    double maximumRate() const;
    QVariantMap metadata() const;
    bool canControl() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;
    bool canGoNext() const;
    bool canGoPrevious() const;

private:
    MprisService *m_service = nullptr;
};
