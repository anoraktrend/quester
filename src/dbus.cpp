#include "dbus.h"

#include "player/mediaplayermanager.h"
#include "player/queuemanager.h"
#include "player/playlistmanager.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDBusObjectPath>
#include <QQuickWindow>
#include <QUrl>
#include <algorithm>
#include <utility>

const int PLAYLIST_PATH_PREFIX_LENGTH = 34;
const qint64 MICROSECONDS_PER_SECOND = 1000000;

QDBusArgument & operator<<(QDBusArgument &argument, const MprisPlaylist &playlist) {
    argument.beginStructure();
    argument << playlist.id << playlist.name << playlist.iconUri;
    argument.endStructure();
    return argument;
}

QDBusArgument & operator<<(QDBusArgument &argument, const MprisActivePlaylist &ap) {
    argument.beginStructure();
    argument << ap.valid << ap.playlist;
    argument.endStructure();
    return argument;
}

const QDBusArgument & operator>>(const QDBusArgument &argument, MprisPlaylist &playlist) {
    argument.beginStructure();
    argument >> playlist.id >> playlist.name >> playlist.iconUri;
    argument.endStructure();
    return argument; // NOLINT
}

const QDBusArgument & operator>>(const QDBusArgument &argument, MprisActivePlaylist &ap) {
    argument.beginStructure();
    argument >> ap.valid;
    argument >> ap.playlist.id >> ap.playlist.name >> ap.playlist.iconUri;
    argument.endStructure();
    return argument; // NOLINT
}

static auto encodePlaylistId(const QString &name) -> QString {
    // Encode UTF-8 playlist name to a D-Bus compatible path
    // First convert to UTF-8, then to hex for safe path characters
    return QStringLiteral("/org/mpris/MediaPlayer2/Playlists/") + QString::fromUtf8(name.toUtf8().toHex());
}

static auto decodePlaylistId(const QDBusObjectPath &path) -> QString {
    QString p = path.path();
    if (p.startsWith("/org/mpris/MediaPlayer2/Playlists/")) {
        QString hex = p.mid(PLAYLIST_PATH_PREFIX_LENGTH);
        // Decode from hex back to UTF-8 string
        return QString::fromUtf8(QByteArray::fromHex(hex.toUtf8()));
    }
    return {};
}

DBusService::DBusService(MediaPlayerManager *player, QueueManager *queue, PlaylistManager *playlists, QObject *parent)
    : QObject(parent)
    , m_player(player)
    , m_queue(queue)
    , m_playlists(playlists)
    , m_connection(QDBusConnection::sessionBus())
{
    // Check if D-Bus connection is valid
    if (!m_connection.isConnected()) {
        qWarning() << "Failed to connect to D-Bus session bus";
        return;
    }

    // Create adaptors
    new MprisRootAdaptor(this);
    new MprisPlayerAdaptor(this);
    new MprisTrackListAdaptor(this);
    new MprisPlaylistsAdaptor(this);

    // Register the MPRIS interface
    if (!m_connection.registerObject("/org/mpris/MediaPlayer2", this, QDBusConnection::ExportAdaptors)) {
        qWarning() << "Failed to register MPRIS object on D-Bus:" << m_connection.lastError().message();
    }

    // Register the MPRIS service - use a well-known name that follows MPRIS specification
    // This follows the convention: org.mpris.MediaPlayer2.<application_name>
    QString serviceName = "org.mpris.MediaPlayer2.quester";
    if (!m_connection.registerService(serviceName)) {
        // If the well-known name is taken, MPRIS says a second instance advertises
        // itself as org.mpris.MediaPlayer2.<name>.process<pid>.  The name must start
        // with a letter - a bare pid is not a valid bus name element, and the daemon
        // rejects the registration ("The name is not a valid well-known name"), which
        // leaves the extra instance invisible to media keys rather than secondary.
        serviceName = QString("org.mpris.MediaPlayer2.quester.process%1")
                          .arg(QCoreApplication::applicationPid());
        if (!m_connection.registerService(serviceName)) {
            qWarning() << "Failed to register MPRIS service on D-Bus:" << m_connection.lastError().message();
        } else {
            qDebug() << "Successfully registered MPRIS service" << serviceName;
        }
    } else {
        qDebug() << "Successfully registered MPRIS service" << serviceName;
    }

    connectPlayerSignals();

    // Emit initial TrackListReplaced
    QString currentTrackId = "/org/mpris/MediaPlayer2/TrackList/NoTrack";
    int currentIndex = m_queue ? m_queue->currentIndex() : -1;
    if (currentIndex != -1) {
        currentTrackId = positionToTrackId(currentIndex);
        if (currentTrackId.isEmpty())
            currentTrackId = "/org/mpris/MediaPlayer2/TrackList/NoTrack";
    }
    emit TrackListReplaced(tracks(), QDBusObjectPath(currentTrackId));

    // Populate initial tracklist
    if (m_queue) {
        const QVariantList queue = m_queue->queue();
        for (const QVariant &v : queue) {
            QString uri = v.toMap().value("url").toString();
            if (!uri.isEmpty())
                createTrackId(uri);
        }
    }
}

DBusService::~DBusService()
= default;

void DBusService::setWindow(QQuickWindow *window)
{
    m_window = window;
}

void DBusService::connectPlayerSignals()
{
    if (!m_player)
        return;

    connect(m_player, &MediaPlayerManager::stateChanged, this, &DBusService::broadcastProperties);
    connect(m_player, &MediaPlayerManager::volumeChanged, this, &DBusService::broadcastProperties);
    connect(m_player, &MediaPlayerManager::loopModeChanged, this, &DBusService::broadcastProperties);
    connect(m_player, &MediaPlayerManager::shuffleChanged, this, &DBusService::broadcastProperties);
    connect(m_player, &MediaPlayerManager::currentMetadataChanged, this, &DBusService::broadcastProperties);
    connect(m_player, &MediaPlayerManager::currentMediaChanged, this, &DBusService::broadcastProperties);
    if (m_queue) {
        connect(m_queue, &QueueManager::currentIndexChanged, this, &DBusService::broadcastProperties);
        connect(m_queue, &QueueManager::queueChanged, this, &DBusService::broadcastProperties);
        connect(m_queue, &QueueManager::playbackModeChanged, this, &DBusService::broadcastProperties);
    }
}

auto DBusService::canGoNext() const -> bool
{
    return m_queue && m_queue->count() > 0;
}

auto DBusService::canGoPrevious() const -> bool
{
    return m_queue && m_queue->count() > 0;
}

auto DBusService::canPlay() const -> bool
{
    return m_player != nullptr;
}

auto DBusService::canPause() const -> bool
{
    return m_player != nullptr;
}

auto DBusService::getMetadataForTrack(const QVariantMap &item) const -> QVariantMap
{
    QVariantMap metadata;

    QString uri = item.value("url").toString();
    QString title = item.value("title").toString();
    QString artist = item.value("artist").toString();
    QString album = item.value("album").toString();
    QString albumArt = item.value("coverArtPath").toString();
    qint64 durationMs = item.value("duration").toLongLong();

    // Only include metadata if we have a valid track
    if (uri.isEmpty() && title.isEmpty() && artist.isEmpty()) {
        return metadata;
    }

    // Create a proper track ID for MPRIS
    QString trackId = createTrackId(uri);
    metadata["mpris:trackid"] = QDBusObjectPath(trackId);

    // Basic track information
    if (!title.isEmpty()) {
        metadata["xesam:title"] = title;
    }
    if (!artist.isEmpty()) {
        metadata["xesam:artist"] = QVariantList() << artist;
    }
    if (!album.isEmpty()) {
        metadata["xesam:album"] = album;
    }
    if (durationMs > 0) {
        metadata["mpris:length"] = static_cast<quint64>(durationMs * 1000);
    }

    // Add album art if available
    if (!albumArt.isEmpty()) {
        if (albumArt.startsWith("file://") || albumArt.startsWith("http://") || albumArt.startsWith("https://")) {
            metadata["mpris:artUrl"] = albumArt;
        } else {
            metadata["mpris:artUrl"] = QUrl::fromLocalFile(albumArt).toString();
        }
    }

    // Add URI
    if (!uri.isEmpty()) {
        metadata["xesam:url"] = uri;
    }

    return metadata;
}

auto DBusService::metadata() const -> QVariantMap
{
    if (!m_queue || m_queue->count() == 0)
        return {};

    const QVariantList queue = m_queue->queue();
    int currentIndex = m_queue->currentIndex();
    if (currentIndex < 0 || currentIndex >= queue.size())
        return {};

    return getMetadataForTrack(queue.at(currentIndex).toMap());
}

auto DBusService::volume() const -> double
{
    return m_player ? m_player->volume() : 0.0;
}

void DBusService::setVolume(double volume)
{
    if (m_player)
        m_player->setVolume(volume);
}

auto DBusService::position() const -> qlonglong
{
    // MediaPlayerManager reports milliseconds; MPRIS wants microseconds
    return m_player ? m_player->position() * 1000 : 0;
}

auto DBusService::playbackStatus() const -> QString
{
    if (!m_player)
        return "Stopped";

    switch (m_player->state()) {
    case MediaPlayerManager::PlaybackState::Playing:
        return "Playing";
    case MediaPlayerManager::PlaybackState::Paused:
        return "Paused";
    case MediaPlayerManager::PlaybackState::Stopped:
    default:
        return "Stopped";
    }
}

void DBusService::setShuffle(bool shuffle)
{
    if (m_queue)
        m_queue->setShuffle(shuffle);
}

auto DBusService::shuffle() const -> bool
{
    return m_queue ? m_queue->shuffle() : false;
}

auto DBusService::loopStatus() const -> QString
{
    if (!m_queue)
        return "None";

    switch (m_queue->loopMode()) {
    case static_cast<int>(MediaPlayerManager::LoopMode::Track):
        return "Track";
    case static_cast<int>(MediaPlayerManager::LoopMode::Queue):
        return "Playlist";
    case static_cast<int>(MediaPlayerManager::LoopMode::Off):
    default:
        return "None";
    }
}

void DBusService::setLoopStatus(const QString &status)
{
    if (!m_queue)
        return;

    if (status == "Track") {
        m_queue->setLoopMode(MediaPlayerManager::LoopMode::Track);
    } else if (status == "Playlist") {
        m_queue->setLoopMode(MediaPlayerManager::LoopMode::Queue);
    } else {
        m_queue->setLoopMode(MediaPlayerManager::LoopMode::Off);
    }
}

void DBusService::quit()
{
    QCoreApplication::quit();
}

void DBusService::raise()
{
    if (m_window) {
        m_window->show();
        m_window->raise();
        m_window->requestActivate();
    }
}

void DBusService::next()
{
    if (m_player)
        m_player->next();
}

void DBusService::previous()
{
    if (m_player)
        m_player->previous();
}

void DBusService::pause()
{
    if (m_player)
        m_player->pause();
}

void DBusService::playPause()
{
    if (!m_player)
        return;

    if (m_player->state() == MediaPlayerManager::PlaybackState::Playing) {
        m_player->pause();
    } else {
        m_player->play();
    }
}

void DBusService::stop()
{
    if (m_player)
        m_player->stop();
}

void DBusService::play()
{
    if (m_player)
        m_player->play();
}

void DBusService::setRate(double rate)
{
    Q_UNUSED(rate);
    // Not supported
}

void DBusService::seek(double offset)
{
    if (!m_player) return;

    QVariantMap meta = metadata();
    qlonglong duration = 0;
    if (meta.contains("mpris:length")) {
        duration = meta["mpris:length"].toLongLong();
    }

    qlonglong currentPosition = position();
    qlonglong newPosition = currentPosition + static_cast<qlonglong>(offset);

    if (newPosition < 0) newPosition = 0;

    if (duration > 0 && newPosition >= duration) {
        next();
        return;
    }

    // Convert microseconds back to milliseconds for the player
    m_player->seek(newPosition / 1000);
    emit seeked(newPosition);
}

void DBusService::setPosition(const QString &trackId, double position)
{
    if (!m_player) return;

    QVariantMap meta = metadata();
    if (meta.contains("mpris:trackid")) {
        QDBusObjectPath currentTrackId = meta["mpris:trackid"].value<QDBusObjectPath>();
        if (currentTrackId.path() != trackId) {
            return;
        }
    }

    auto newPosition = static_cast<qlonglong>(position);
    if (newPosition < 0) newPosition = 0;

    qlonglong duration = 0;
    if (meta.contains("mpris:length")) {
        duration = meta["mpris:length"].toLongLong();
    }
    if (duration > 0 && newPosition > duration) {
        newPosition = duration;
    }

    m_player->seek(newPosition / 1000);
    emit seeked(newPosition);
}

void DBusService::openUri(const QString &uri)
{
    if (!m_queue) return;

    QVariantMap item;
    item["url"] = uri;
    item["title"] = QUrl(uri).fileName();
    m_queue->addToQueue(QUrl(uri), item);
}

// Track List interface implementation
auto DBusService::tracks() const -> QList<QDBusObjectPath>
{
    QList<QDBusObjectPath> trackList;
    if (!m_queue)
        return trackList;

    const QVariantList queue = m_queue->queue();
    for (const QVariant &v : queue) {
        QString uri = v.toMap().value("url").toString();
        trackList.append(QDBusObjectPath(createTrackId(uri)));
    }

    return trackList;
}

auto DBusService::getTracksMetadata(const QList<QDBusObjectPath> &trackIds) const -> QList<QVariantMap>
{
    QList<QVariantMap> result;
    if (!m_queue)
        return result;

    const QVariantList queue = m_queue->queue();
    for (const auto &trackId : trackIds) {
        int position = trackIdToPosition(trackId.path());
        if (position != -1 && position < queue.size()) {
            result.append(getMetadataForTrack(queue.at(position).toMap()));
        } else {
            result.append(QVariantMap());
        }
    }
    return result;
}

void DBusService::addTrack(const QString &uri, const QDBusObjectPath &afterTrack, bool setAsCurrent)
{
    if (!m_queue)
        return;

    QVariantMap item;
    item["url"] = uri;
    item["title"] = QUrl(uri).fileName();
    m_queue->addToQueue(QUrl(uri), item);

    QString trackId = createTrackId(uri);
    QDBusObjectPath newTrack(trackId);

    // Emit TrackAdded signal
    emit TrackAdded(newTrack, afterTrack);

    // If setAsCurrent is true, play the newly added track
    if (setAsCurrent) {
        const QVariantList queue = m_queue->queue();
        for (int i = 0; i < queue.size(); ++i) {
            if (queue[i].toMap().value("url").toString() == uri) {
                m_queue->playQueueIndex(i);
                break;
            }
        }
    }
}

void DBusService::removeTrack(const QDBusObjectPath &trackId)
{
    if (!m_queue)
        return;

    QString uri = uriFromTrackId(trackId.path());
    if (uri.isEmpty())
        return;

    const QVariantList queue = m_queue->queue();
    for (int i = 0; i < queue.size(); ++i) {
        if (queue[i].toMap().value("url").toString() == uri) {
            m_queue->removeFromQueue(i);
            emit TrackRemoved(trackId);
            m_trackIdToUri.remove(trackId.path());
            m_uriToTrackId.remove(uri);
            break;
        }
    }
}

void DBusService::goNext()
{
    next();
}

void DBusService::goPrevious()
{
    previous();
}

void DBusService::goTo(const QDBusObjectPath &trackId)
{
    if (!m_queue)
        return;

    QString uri = uriFromTrackId(trackId.path());
    if (uri.isEmpty())
        return;

    const QVariantList queue = m_queue->queue();
    for (int i = 0; i < queue.size(); ++i) {
        if (queue[i].toMap().value("url").toString() == uri) {
            m_queue->playQueueIndex(i);
            return;
        }
    }
}

auto DBusService::createTrackId(const QString &uri) const -> QString
{
    if (m_uriToTrackId.contains(uri))
        return m_uriToTrackId.value(uri);

    // Create a unique track ID based on the URI
    QString hash = QString::number(qHash(uri));
    QString trackId = "/org/mpris/MediaPlayer2/Track/" + hash;

    m_trackIdToUri.insert(trackId, uri);
    m_uriToTrackId.insert(uri, trackId);

    return trackId;
}

auto DBusService::uriFromTrackId(const QString &trackId) const -> QString
{
    if (!m_trackIdToUri.contains(trackId))
        return {};

    return m_trackIdToUri.value(trackId);
}

auto DBusService::trackIdToPosition(const QString &trackId) const -> int
{
    QString uri = uriFromTrackId(trackId);
    if (uri.isEmpty() || !m_queue)
        return -1;

    const QVariantList queue = m_queue->queue();
    for (int i = 0; i < queue.size(); ++i) {
        if (queue[i].toMap().value("url").toString() == uri) {
            return i;
        }
    }
    return -1;
}

auto DBusService::positionToTrackId(int position) const -> QString
{
    if (!m_queue || position < 0)
        return {};

    const QVariantList queue = m_queue->queue();
    if (position >= queue.size())
        return {};

    QString uri = queue[position].toMap().value("url").toString();
    if (m_uriToTrackId.contains(uri))
        return m_uriToTrackId.value(uri);

    return {};
}

auto DBusService::playlistCount() const -> quint32
{
    if (!m_playlists)
        return 0;
    return static_cast<quint32>(m_playlists->getAllPlaylists().count());
}

auto DBusService::orderings() const -> QStringList
{
    return {QStringLiteral("Alphabetical")};
}

auto DBusService::activePlaylist() const -> MprisActivePlaylist
{
    // No persistent "active" playlist concept; the current queue is not a playlist object.
    return {.valid=false, .playlist={.id=QDBusObjectPath("/"), .name="", .iconUri=""}};
}

void DBusService::activatePlaylist(const QDBusObjectPath &playlistId)
{
    if (!m_playlists || !m_queue) return;
    QString name = decodePlaylistId(playlistId);
    if (name.isEmpty()) return;

    auto playlist = m_playlists->getPlaylistByName(name);
    if (playlist) {
        m_playlists->loadPlaylistToQueue(playlist->id);
        play();
    }
}

auto DBusService::getPlaylists(quint32 index, quint32 maxCount, const QString &order, bool reverseOrder) -> QList<MprisPlaylist>
{
    QList<MprisPlaylist> result;
    if (!m_playlists) return result;

    QStringList names;
    const QVariantList playlists = m_playlists->getAllPlaylists();
    for (const QVariant &v : playlists) {
        names.append(v.toMap().value("name").toString());
    }

    if (order == "Alphabetical") {
        names.sort(Qt::CaseInsensitive);
    }
    if (reverseOrder) {
        std::ranges::reverse(names);
    }

    if (std::cmp_greater_equal(index, names.size())) return result;

    int count = (maxCount == 0) ? static_cast<int>(names.size() - index)
                                : std::min(static_cast<int>(maxCount), static_cast<int>(names.size() - index));

    for (int i = 0; i < count; ++i) {
        QString name = names[index + i];
        result.append({.id=QDBusObjectPath(encodePlaylistId(name)), .name=name, .iconUri=""});
    }
    return result;
}

void DBusService::broadcastProperties()
{
    // KISS: Only broadcast properties that actually change infrequently.
    // Per MPRIS spec, Position should NOT be broadcasted as it changes continuously.
    QVariantMap changedProperties;
    changedProperties["Metadata"] = metadata();
    changedProperties["PlaybackStatus"] = playbackStatus();
    changedProperties["Volume"] = volume();
    changedProperties["LoopStatus"] = loopStatus();
    changedProperties["Shuffle"] = shuffle();
    changedProperties["CanGoNext"] = canGoNext();
    changedProperties["CanGoPrevious"] = canGoPrevious();

    // Manually emit org.freedesktop.DBus.Properties.PropertiesChanged
    QDBusMessage msg = QDBusMessage::createSignal(
        "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties",
        "PropertiesChanged");
    msg << "org.mpris.MediaPlayer2.Player" << changedProperties << QStringList();
    m_connection.send(msg);
}

// --- MprisRootAdaptor Implementation ---

MprisRootAdaptor::MprisRootAdaptor(DBusService *parent) : QDBusAbstractAdaptor(parent), m_service(parent) { setAutoRelaySignals(true); }
auto MprisRootAdaptor::canQuit() const -> bool { return m_service->canQuit(); }
auto MprisRootAdaptor::fullscreen() const -> bool { return m_service->fullscreen(); }
auto MprisRootAdaptor::canSetFullscreen() const -> bool { return m_service->canSetFullscreen(); }
auto MprisRootAdaptor::canRaise() const -> bool { return m_service->canRaise(); }
auto MprisRootAdaptor::hasTrackList() const -> bool { return true; }
auto MprisRootAdaptor::identity() const -> QString { return m_service->identity(); }
auto MprisRootAdaptor::desktopEntry() const -> QString { return "quester"; }
auto MprisRootAdaptor::supportedUriSchemes() const -> QStringList { return {"file"}; }
auto MprisRootAdaptor::supportedMimeTypes() const -> QStringList { return {"audio/mpeg", "audio/ogg", "audio/flac", "audio/wav"}; }
void MprisRootAdaptor::Quit() { m_service->quit(); }
void MprisRootAdaptor::Raise() { m_service->raise(); }

// --- MprisPlayerAdaptor Implementation ---

MprisPlayerAdaptor::MprisPlayerAdaptor(DBusService *parent) : QDBusAbstractAdaptor(parent), m_service(parent) {
    setAutoRelaySignals(true);
    connect(parent, &DBusService::seeked, this, &MprisPlayerAdaptor::Seeked);
}
auto MprisPlayerAdaptor::canGoNext() const -> bool { return m_service->canGoNext(); }
auto MprisPlayerAdaptor::canGoPrevious() const -> bool { return m_service->canGoPrevious(); }
auto MprisPlayerAdaptor::canPlay() const -> bool { return m_service->canPlay(); }
auto MprisPlayerAdaptor::canPause() const -> bool { return m_service->canPause(); }
auto MprisPlayerAdaptor::canSeek() const -> bool { return m_service->canSeek(); }
auto MprisPlayerAdaptor::canControl() const -> bool { return m_service->canControl(); }
auto MprisPlayerAdaptor::rate() const -> double { return m_service->rate(); }
void MprisPlayerAdaptor::setRate(double rate) { m_service->setRate(rate); }
auto MprisPlayerAdaptor::minimumRate() const -> double { return m_service->minimumRate(); }
auto MprisPlayerAdaptor::maximumRate() const -> double { return m_service->maximumRate(); }
auto MprisPlayerAdaptor::shuffle() const -> bool { return m_service->shuffle(); }
void MprisPlayerAdaptor::setShuffle(bool shuffle) { m_service->setShuffle(shuffle); }
auto MprisPlayerAdaptor::loopStatus() const -> QString { return m_service->loopStatus(); }
void MprisPlayerAdaptor::setLoopStatus(const QString &status) { m_service->setLoopStatus(status); }
auto MprisPlayerAdaptor::metadata() const -> QVariantMap { return m_service->metadata(); }
auto MprisPlayerAdaptor::volume() const -> double { return m_service->volume(); }
void MprisPlayerAdaptor::setVolume(double volume) { m_service->setVolume(volume); }
auto MprisPlayerAdaptor::position() const -> qlonglong { return m_service->position(); }
auto MprisPlayerAdaptor::playbackStatus() const -> QString { return m_service->playbackStatus(); }

void MprisPlayerAdaptor::Next() { m_service->next(); }
void MprisPlayerAdaptor::Previous() { m_service->previous(); }
void MprisPlayerAdaptor::Pause() { m_service->pause(); }
void MprisPlayerAdaptor::PlayPause() { m_service->playPause(); }
void MprisPlayerAdaptor::Stop() { m_service->stop(); }
void MprisPlayerAdaptor::Play() { m_service->play(); }
void MprisPlayerAdaptor::Seek(qlonglong offset) { m_service->seek(static_cast<double>(offset)); }
void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath &trackId, qlonglong position) { m_service->setPosition(trackId.path(), static_cast<double>(position)); }
void MprisPlayerAdaptor::OpenUri(const QString &uri) { m_service->openUri(uri); }

// --- MprisTrackListAdaptor Implementation ---

MprisTrackListAdaptor::MprisTrackListAdaptor(DBusService *parent) : QDBusAbstractAdaptor(parent), m_service(parent) {
    connect(parent, &DBusService::TrackListReplaced, this, &MprisTrackListAdaptor::TrackListReplaced);
    connect(parent, &DBusService::TrackAdded, this, &MprisTrackListAdaptor::TrackAdded);
    connect(parent, &DBusService::TrackRemoved, this, &MprisTrackListAdaptor::TrackRemoved);
    connect(parent, &DBusService::TrackMetadataChanged, this, &MprisTrackListAdaptor::TrackMetadataChanged);
}

auto MprisTrackListAdaptor::tracks() const -> QList<QDBusObjectPath> {
    return m_service->tracks();
}

auto MprisTrackListAdaptor::canEditTracks() const -> bool { return m_service->canEditTracks(); }

auto MprisTrackListAdaptor::GetTracksMetadata(const QList<QDBusObjectPath> &trackIds) -> QList<QVariantMap> {
    return m_service->getTracksMetadata(trackIds);
}

void MprisTrackListAdaptor::AddTrack(const QString &uri, const QDBusObjectPath &afterTrack, bool setAsCurrent) {
    m_service->addTrack(uri, afterTrack, setAsCurrent);
}

void MprisTrackListAdaptor::RemoveTrack(const QDBusObjectPath &trackId) {
    m_service->removeTrack(trackId);
}

void MprisTrackListAdaptor::GoTo(const QDBusObjectPath &trackId) {
    m_service->goTo(trackId);
}

void MprisTrackListAdaptor::GoNext() { m_service->goNext(); }
void MprisTrackListAdaptor::GoPrevious() { m_service->goPrevious(); }

// --- MprisPlaylistsAdaptor Implementation ---

MprisPlaylistsAdaptor::MprisPlaylistsAdaptor(DBusService *parent) : QDBusAbstractAdaptor(parent), m_service(parent) {
    setAutoRelaySignals(true);
}

auto MprisPlaylistsAdaptor::playlistCount() const -> quint32 { return m_service->playlistCount(); }
auto MprisPlaylistsAdaptor::orderings() const -> QStringList { return m_service->orderings(); }
auto MprisPlaylistsAdaptor::activePlaylist() const -> MprisActivePlaylist { return m_service->activePlaylist(); }

void MprisPlaylistsAdaptor::ActivatePlaylist(const QDBusObjectPath &PlaylistId) {
    m_service->activatePlaylist(PlaylistId);
}

auto MprisPlaylistsAdaptor::GetPlaylists(quint32 Index, quint32 MaxCount, const QString &Order, bool ReverseOrder) -> QList<MprisPlaylist> {
    return m_service->getPlaylists(Index, MaxCount, Order, ReverseOrder);
}
