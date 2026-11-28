// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "mpris.h"

#include "audioengine.h"
#include "playlistmodel.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QQuickWindow>

static const QString mprisServiceName()
{
    return QStringLiteral("org.mpris.MediaPlayer2.quester2");
}

static const QString mprisObjectPath()
{
    return QStringLiteral("/org/mpris/MediaPlayer2");
}

static const QString mprisPlayerInterface()
{
    return QStringLiteral("org.mpris.MediaPlayer2.Player");
}

static const QString mprisTrackIdPrefix()
{
    return QStringLiteral("/org/kde/quester2/Track/");
}

MprisService::MprisService(QQuickWindow *window, AudioEngine *engine, PlaylistModel *model,
                           QObject *parent)
    : QObject(parent)
    , m_window(window)
    , m_engine(engine)
    , m_model(model)
    , m_playerAdaptor(new MprisPlayerAdaptor(this))
{
    new MprisRootAdaptor(this);

    connect(m_engine, &AudioEngine::stateChanged, this, [this]() {
        emitPropertiesChanged({{QStringLiteral("PlaybackStatus"), m_playerAdaptor->playbackStatus()}});
    });
    connect(m_engine, &AudioEngine::currentTrackChanged, this, [this]() {
        emitPropertiesChanged({{QStringLiteral("Metadata"), metadata()}});
    });
    connect(m_engine, &AudioEngine::sought, this, [this](qlonglong positionMs) {
        Q_EMIT m_playerAdaptor->Seeked(positionMs * 1000);
    });
    connect(m_engine, &AudioEngine::volumeChanged, this, [this]() {
        emitPropertiesChanged({{QStringLiteral("Volume"), m_playerAdaptor->volume()}});
    });
    connect(m_engine, &AudioEngine::shufflingChanged, this, [this]() {
        emitPropertiesChanged({{QStringLiteral("Shuffle"), m_playerAdaptor->shuffle()}});
    });
    connect(m_engine, &AudioEngine::repeatModeChanged, this, [this]() {
        emitPropertiesChanged({{QStringLiteral("LoopStatus"), m_playerAdaptor->loopStatus()}});
    });
    if (m_model) {
        connect(m_model, &PlaylistModel::countChanged, this, [this]() {
            emitPropertiesChanged({{QStringLiteral("CanGoNext"), m_playerAdaptor->canGoNext()},
                                   {QStringLiteral("CanGoPrevious"), m_playerAdaptor->canGoPrevious()},
                                   {QStringLiteral("CanPlay"), m_playerAdaptor->canPlay()},
                                   {QStringLiteral("CanPause"), m_playerAdaptor->canPause()}});
        });
    }
}

bool MprisService::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString serviceName = mprisServiceName();
    if (!bus.registerService(serviceName)) {
        qWarning() << "Could not register" << serviceName
                   << "on the session bus (another instance may be running).";
        return false;
    }
    if (!bus.registerObject(mprisObjectPath(), this, QDBusConnection::ExportAdaptors)) {
        qWarning() << "Could not register the MPRIS object" << mprisObjectPath();
        return false;
    }
    m_registered = true;
    return true;
}

QQuickWindow *MprisService::window() const
{
    return m_window;
}

AudioEngine *MprisService::engine() const
{
    return m_engine;
}

PlaylistModel *MprisService::model() const
{
    return m_model;
}

QString MprisService::playbackStatus() const
{
    if (!m_engine) {
        return QStringLiteral("Stopped");
    }
    switch (m_engine->state()) {
    case AudioEngine::PlaybackState::Playing:
        return QStringLiteral("Playing");
    case AudioEngine::PlaybackState::Paused:
        return QStringLiteral("Paused");
    case AudioEngine::PlaybackState::Stopped:
        return QStringLiteral("Stopped");
    }
    return QStringLiteral("Stopped");
}

QString MprisService::loopStatus() const
{
    if (!m_engine) {
        return QStringLiteral("None");
    }
    switch (m_engine->repeatMode()) {
    case AudioEngine::RepeatMode::None:
        return QStringLiteral("None");
    case AudioEngine::RepeatMode::One:
        return QStringLiteral("Track");
    case AudioEngine::RepeatMode::All:
        return QStringLiteral("Playlist");
    }
    return QStringLiteral("None");
}

void MprisService::setLoopStatus(const QString &loopStatus)
{
    if (!m_engine) {
        return;
    }
    if (loopStatus == QLatin1String("Track")) {
        m_engine->setRepeatMode(AudioEngine::RepeatMode::One);
    } else if (loopStatus == QLatin1String("Playlist")) {
        m_engine->setRepeatMode(AudioEngine::RepeatMode::All);
    } else {
        m_engine->setRepeatMode(AudioEngine::RepeatMode::None);
    }
}

QVariantMap MprisService::metadata() const
{
    QVariantMap map;
    const Track *track = m_engine ? m_engine->currentTrack() : nullptr;
    if (!track) {
        return map;
    }
    map.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(currentTrackPath()));
    map.insert(QStringLiteral("mpris:length"), track->durationMs * 1000);
    if (!track->artFileUrl.isEmpty()) {
        map.insert(QStringLiteral("mpris:artUrl"), track->artFileUrl.toString());
    }
    if (!track->title.isEmpty()) {
        map.insert(QStringLiteral("xesam:title"), track->title);
    }
    map.insert(QStringLiteral("xesam:artist"), QStringList{track->artist});
    if (!track->album.isEmpty()) {
        map.insert(QStringLiteral("xesam:album"), track->album);
    }
    map.insert(QStringLiteral("xesam:url"), track->url.toString());
    return map;
}

QDBusObjectPath MprisService::currentTrackPath() const
{
    if (!m_engine || m_engine->currentIndex() < 0) {
        return QDBusObjectPath();
    }
    return QDBusObjectPath(mprisTrackIdPrefix() + QString::number(m_engine->currentIndex()));
}

void MprisService::emitPropertiesChanged(const QVariantMap &changedProperties)
{
    if (!m_registered) {
        return;
    }
    QDBusMessage message = QDBusMessage::createSignal(mprisObjectPath(),
                                                      QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("PropertiesChanged"));
    message << mprisPlayerInterface() << changedProperties << QStringList();
    QDBusConnection::sessionBus().send(message);
}

MprisRootAdaptor::MprisRootAdaptor(MprisService *service)
    : QDBusAbstractAdaptor(service)
    , m_service(service)
{
}

void MprisRootAdaptor::Raise()
{
    QQuickWindow *window = m_service->window();
    if (!window) {
        return;
    }
    window->show();
    window->raise();
    window->requestActivate();
}

void MprisRootAdaptor::Quit()
{
    QCoreApplication::quit();
}

bool MprisRootAdaptor::canQuit() const
{
    return true;
}

bool MprisRootAdaptor::canRaise() const
{
    return m_service->window() != nullptr;
}

bool MprisRootAdaptor::hasTrackList() const
{
    return false;
}

QString MprisRootAdaptor::identity() const
{
    return QStringLiteral("Quester 2");
}

QString MprisRootAdaptor::desktopEntry() const
{
    return QStringLiteral("org.kde.quester2");
}

QStringList MprisRootAdaptor::supportedUriSchemes() const
{
    return {QStringLiteral("file")};
}

QStringList MprisRootAdaptor::supportedMimeTypes() const
{
    return {QStringLiteral("audio/mpeg"),  QStringLiteral("audio/flac"),
            QStringLiteral("audio/ogg"),   QStringLiteral("audio/opus"),
            QStringLiteral("audio/wav"),   QStringLiteral("audio/x-wav"),
            QStringLiteral("audio/mp4"),   QStringLiteral("audio/x-m4a")};
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisService *service)
    : QDBusAbstractAdaptor(service)
    , m_service(service)
{
}

void MprisPlayerAdaptor::Play()
{
    if (m_service->engine()) {
        m_service->engine()->playPause();
    }
}

void MprisPlayerAdaptor::Pause()
{
    if (m_service->engine()) {
        m_service->engine()->pause();
    }
}

void MprisPlayerAdaptor::PlayPause()
{
    if (m_service->engine()) {
        m_service->engine()->playPause();
    }
}

void MprisPlayerAdaptor::Stop()
{
    if (m_service->engine()) {
        m_service->engine()->stop();
    }
}

void MprisPlayerAdaptor::Next()
{
    if (m_service->engine()) {
        m_service->engine()->next();
    }
}

void MprisPlayerAdaptor::Previous()
{
    if (m_service->engine()) {
        m_service->engine()->previous();
    }
}

void MprisPlayerAdaptor::Seek(qlonglong offsetUs)
{
    AudioEngine *engine = m_service->engine();
    if (engine) {
        engine->seek(engine->position() + offsetUs / 1000);
    }
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath &trackId, qlonglong positionUs)
{
    AudioEngine *engine = m_service->engine();
    if (!engine) {
        return;
    }
    if (trackId.path() != m_service->currentTrackPath().path()) {
        return;
    }
    engine->seek(positionUs / 1000);
}

void MprisPlayerAdaptor::OpenUri(const QString &uri)
{
    AudioEngine *engine = m_service->engine();
    PlaylistModel *model = m_service->model();
    if (!engine || !model) {
        return;
    }
    const QUrl url(uri);
    if (!url.isLocalFile()) {
        return;
    }
    // Play the file if it is already in the library; otherwise add it first.
    const QString path = url.toLocalFile();
    if (const int existing = model->rowForPath(path); existing >= 0) {
        engine->play(existing);
        return;
    }
    model->addFiles({url});
    engine->play(model->count() - 1);
}

QString MprisPlayerAdaptor::playbackStatus() const
{
    return m_service->playbackStatus();
}

QString MprisPlayerAdaptor::loopStatus() const
{
    return m_service->loopStatus();
}

void MprisPlayerAdaptor::setLoopStatus(const QString &loopStatus)
{
    m_service->setLoopStatus(loopStatus);
}

bool MprisPlayerAdaptor::shuffle() const
{
    AudioEngine *engine = m_service->engine();
    return engine && engine->shuffling();
}

void MprisPlayerAdaptor::setShuffle(bool shuffle)
{
    AudioEngine *engine = m_service->engine();
    if (engine) {
        engine->setShuffling(shuffle);
    }
}

double MprisPlayerAdaptor::volume() const
{
    AudioEngine *engine = m_service->engine();
    return engine ? static_cast<double>(engine->volume()) : 1.0;
}

void MprisPlayerAdaptor::setVolume(double volume)
{
    AudioEngine *engine = m_service->engine();
    if (engine) {
        engine->setVolume(qBound(0.0, volume, 1.0));
    }
}

qlonglong MprisPlayerAdaptor::position() const
{
    AudioEngine *engine = m_service->engine();
    return engine ? engine->position() * 1000 : 0;
}

double MprisPlayerAdaptor::rate() const
{
    return 1.0;
}

void MprisPlayerAdaptor::setRate(double rate)
{
    Q_UNUSED(rate) // playback rate is fixed at 1.0 (see MinimumRate/MaximumRate)
}

double MprisPlayerAdaptor::minimumRate() const
{
    return 1.0;
}

double MprisPlayerAdaptor::maximumRate() const
{
    return 1.0;
}

QVariantMap MprisPlayerAdaptor::metadata() const
{
    return m_service->metadata();
}

bool MprisPlayerAdaptor::canControl() const
{
    return true;
}

bool MprisPlayerAdaptor::canPlay() const
{
    PlaylistModel *model = m_service->model();
    return model && model->count() > 0;
}

bool MprisPlayerAdaptor::canPause() const
{
    return canPlay();
}

bool MprisPlayerAdaptor::canSeek() const
{
    AudioEngine *engine = m_service->engine();
    return engine && engine->hasCurrent();
}

bool MprisPlayerAdaptor::canGoNext() const
{
    return canPlay();
}

bool MprisPlayerAdaptor::canGoPrevious() const
{
    return canPlay();
}

#include "moc_mpris.cpp"
