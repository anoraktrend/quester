#include "playlistmanager.h"
#include "librarydatabase.h"
#include <QFile>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QDebug>

PlaylistManager::PlaylistManager(LibraryDatabase *database, QObject *parent)
    : QObject(parent)
    , m_database(database)
{
}

PlaylistManager::~PlaylistManager() = default;

QVariantList PlaylistManager::getAllPlaylists() const
{
    QVariantList result;
    // Query playlists table
    QMutexLocker locker(&m_database->m_mutex);
    QSqlQuery query(m_database->m_db);
    query.exec("SELECT id, name, description, created, modified FROM playlists ORDER BY name");

    while (query.next()) {
        QVariantMap map;
        map["id"] = query.value(0).toLongLong();
        map["name"] = query.value(1).toString();
        map["description"] = query.value(2).toString();
        map["created"] = query.value(3).toLongLong();
        map["modified"] = query.value(4).toLongLong();
        result.append(map);
    }

    return result;
}

std::optional<PlaylistManager::Playlist> PlaylistManager::getPlaylist(qint64 id) const
{
    QMutexLocker locker(&m_database->m_mutex);
    QSqlQuery query(m_database->m_db);
    query.prepare("SELECT id, name, description, created, modified FROM playlists WHERE id = ?");
    query.addBindValue(id);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    Playlist playlist;
    playlist.id = query.value(0).toLongLong();
    playlist.name = query.value(1).toString();
    playlist.description = query.value(2).toString();
    playlist.created = query.value(3).toLongLong();
    playlist.modified = query.value(4).toLongLong();

    // Get track count
    QSqlQuery countQuery(m_database->m_db);
    countQuery.prepare("SELECT COUNT(*) FROM playlist_tracks WHERE playlist_id = ?");
    countQuery.addBindValue(id);
    if (countQuery.exec() && countQuery.next()) {
        playlist.trackCount = countQuery.value(0).toInt();
    }

    return playlist;
}

std::optional<PlaylistManager::Playlist> PlaylistManager::getPlaylistByName(const QString &name) const
{
    QMutexLocker locker(&m_database->m_mutex);
    QSqlQuery query(m_database->m_db);
    query.prepare("SELECT id, name, description, created, modified FROM playlists WHERE name = ?");
    query.addBindValue(name);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    Playlist playlist;
    playlist.id = query.value(0).toLongLong();
    playlist.name = query.value(1).toString();
    playlist.description = query.value(2).toString();
    playlist.created = query.value(3).toLongLong();
    playlist.modified = query.value(4).toLongLong();

    return playlist;
}

qint64 PlaylistManager::createPlaylist(const QString &name, const QString &description)
{
    if (name.isEmpty()) return -1;

    QMutexLocker locker(&m_database->m_mutex);

    // Check if exists
    QSqlQuery checkQuery(m_database->m_db);
    checkQuery.prepare("SELECT id FROM playlists WHERE name = ?");
    checkQuery.addBindValue(name);
    if (checkQuery.exec() && checkQuery.next()) {
        return checkQuery.value(0).toLongLong(); // Already exists
    }

    qint64 now = QDateTime::currentSecsSinceEpoch();

    QSqlQuery query(m_database->m_db);
    query.prepare("INSERT INTO playlists (name, description, created, modified) VALUES (?, ?, ?, ?)");
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(now);
    query.addBindValue(now);

    if (!query.exec()) {
        qWarning() << "Failed to create playlist:" << query.lastError().text();
        return -1;
    }

    qint64 id = query.lastInsertId().toLongLong();
    emit playlistCreated(id, name);
    return id;
}

bool PlaylistManager::renamePlaylist(qint64 id, const QString &newName)
{
    if (newName.isEmpty()) return false;

    QMutexLocker locker(&m_database->m_mutex);

    QSqlQuery query(m_database->m_db);
    query.prepare("UPDATE playlists SET name = ?, modified = ? WHERE id = ?");
    query.addBindValue(newName);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    query.addBindValue(id);

    if (!query.exec()) {
        qWarning() << "Failed to rename playlist:" << query.lastError().text();
        return false;
    }

    emit playlistUpdated(id);
    return query.numRowsAffected() > 0;
}

bool PlaylistManager::deletePlaylist(qint64 id)
{
    QMutexLocker locker(&m_database->m_mutex);

    QSqlQuery query(m_database->m_db);
    query.prepare("DELETE FROM playlists WHERE id = ?");
    query.addBindValue(id);

    if (!query.exec()) {
        qWarning() << "Failed to delete playlist:" << query.lastError().text();
        return false;
    }

    emit playlistDeleted(id);
    return query.numRowsAffected() > 0;
}

QVariantList PlaylistManager::getPlaylistTracks(qint64 playlistId) const
{
    QVariantList result;
    QMutexLocker locker(&m_database->m_mutex);

    QSqlQuery query(m_database->m_db);
    query.prepare(R"(
        SELECT pt.track_id, pt.position, t.file_path, t.title, t.artist, t.album,
               t.duration, t.cover_art_path, t.musicbrainz_trackid
        FROM playlist_tracks pt
        JOIN tracks t ON pt.track_id = t.id
        WHERE pt.playlist_id = ?
        ORDER BY pt.position
    )");
    query.addBindValue(playlistId);

    if (!query.exec()) {
        qWarning() << "Failed to get playlist tracks:" << query.lastError().text();
        return result;
    }

    while (query.next()) {
        QVariantMap map;
        map["trackId"] = query.value(0).toLongLong();
        map["position"] = query.value(1).toInt();
        map["filePath"] = query.value(2).toString();
        map["title"] = query.value(3).toString();
        map["artist"] = query.value(4).toString();
        map["album"] = query.value(5).toString();
        map["duration"] = query.value(6).toLongLong();
        map["coverArtPath"] = query.value(7).toString();
        map["musicBrainzTrackId"] = query.value(8).toString();
        map["url"] = QUrl::fromLocalFile(query.value(2).toString()).toString();
        result.append(map);
    }

    return result;
}

bool PlaylistManager::addTrackToPlaylist(qint64 playlistId, qint64 trackId, const QUrl &url, const QVariantMap &metadata)
{
    QMutexLocker locker(&m_database->m_mutex);

    // Get next position
    QSqlQuery posQuery(m_database->m_db);
    posQuery.prepare("SELECT COALESCE(MAX(position), -1) + 1 FROM playlist_tracks WHERE playlist_id = ?");
    posQuery.addBindValue(playlistId);
    int position = 0;
    if (posQuery.exec() && posQuery.next()) {
        position = posQuery.value(0).toInt();
    }

    QSqlQuery query(m_database->m_db);
    query.prepare("INSERT INTO playlist_tracks (playlist_id, track_id, position) VALUES (?, ?, ?)");
    query.addBindValue(playlistId);
    query.addBindValue(trackId);
    query.addBindValue(position);

    if (!query.exec()) {
        qWarning() << "Failed to add track to playlist:" << query.lastError().text();
        return false;
    }

    // Update playlist modified time
    QSqlQuery updateQuery(m_database->m_db);
    updateQuery.prepare("UPDATE playlists SET modified = ? WHERE id = ?");
    updateQuery.addBindValue(QDateTime::currentSecsSinceEpoch());
    updateQuery.addBindValue(playlistId);
    updateQuery.exec();

    emit playlistTracksChanged(playlistId);
    return true;
}

bool PlaylistManager::removeTrackFromPlaylist(qint64 playlistId, qint64 trackId)
{
    QMutexLocker locker(&m_database->m_mutex);

    QSqlQuery query(m_database->m_db);
    query.prepare("DELETE FROM playlist_tracks WHERE playlist_id = ? AND track_id = ?");
    query.addBindValue(playlistId);
    query.addBindValue(trackId);

    if (!query.exec()) {
        qWarning() << "Failed to remove track from playlist:" << query.lastError().text();
        return false;
    }

    // Reorder positions
    QSqlQuery reorderQuery(m_database->m_db);
    reorderQuery.prepare(R"(
        UPDATE playlist_tracks SET position = (
            SELECT COUNT(*) FROM playlist_tracks pt2
            WHERE pt2.playlist_id = playlist_tracks.playlist_id
            AND pt2.position <= playlist_tracks.position
        ) - 1
        WHERE playlist_id = ?
    )");
    reorderQuery.addBindValue(playlistId);
    reorderQuery.exec();

    emit playlistTracksChanged(playlistId);
    return query.numRowsAffected() > 0;
}

bool PlaylistManager::moveTrackInPlaylist(qint64 playlistId, qint64 trackId, int newPosition)
{
    QMutexLocker locker(&m_database->m_mutex);

    // Get current position
    QSqlQuery currentQuery(m_database->m_db);
    currentQuery.prepare("SELECT position FROM playlist_tracks WHERE playlist_id = ? AND track_id = ?");
    currentQuery.addBindValue(playlistId);
    currentQuery.addBindValue(trackId);

    if (!currentQuery.exec() || !currentQuery.next()) {
        return false;
    }

    int oldPosition = currentQuery.value(0).toInt();
    if (oldPosition == newPosition) return true;

    // Shift other tracks
    if (oldPosition < newPosition) {
        // Moving down: shift tracks up
        QSqlQuery shiftQuery(m_database->m_db);
        shiftQuery.prepare(R"(
            UPDATE playlist_tracks
            SET position = position - 1
            WHERE playlist_id = ? AND position > ? AND position <= ?
        )");
        shiftQuery.addBindValue(playlistId);
        shiftQuery.addBindValue(oldPosition);
        shiftQuery.addBindValue(newPosition);
        shiftQuery.exec();
    } else {
        // Moving up: shift tracks down
        QSqlQuery shiftQuery(m_database->m_db);
        shiftQuery.prepare(R"(
            UPDATE playlist_tracks
            SET position = position + 1
            WHERE playlist_id = ? AND position >= ? AND position < ?
        )");
        shiftQuery.addBindValue(playlistId);
        shiftQuery.addBindValue(newPosition);
        shiftQuery.addBindValue(oldPosition);
        shiftQuery.exec();
    }

    // Update the track's position
    QSqlQuery updateQuery(m_database->m_db);
    updateQuery.prepare("UPDATE playlist_tracks SET position = ? WHERE playlist_id = ? AND track_id = ?");
    updateQuery.addBindValue(newPosition);
    updateQuery.addBindValue(playlistId);
    updateQuery.addBindValue(trackId);

    if (!updateQuery.exec()) {
        qWarning() << "Failed to move track in playlist:" << updateQuery.lastError().text();
        return false;
    }

    emit playlistTracksChanged(playlistId);
    return true;
}

void PlaylistManager::clearPlaylist(qint64 playlistId)
{
    QMutexLocker locker(&m_database->m_mutex);

    QSqlQuery query(m_database->m_db);
    query.prepare("DELETE FROM playlist_tracks WHERE playlist_id = ?");
    query.addBindValue(playlistId);
    query.exec();

    emit playlistTracksChanged(playlistId);
}

bool PlaylistManager::importM3U(const QString &filePath, const QString &playlistName)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    QString name = playlistName;
    if (name.isEmpty()) {
        name = QFileInfo(filePath).baseName();
    }

    qint64 playlistId = createPlaylist(name);
    if (playlistId == -1) return false;

    QString line;
    QUrl baseUrl = QUrl::fromLocalFile(QFileInfo(filePath).absolutePath());

    while (in.readLineInto(&line)) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;

        QUrl url(line);
        if (!url.isValid()) {
            // Relative path
            url = baseUrl.resolved(QUrl::fromUserInput(line));
        }

        // Try to find track in database
        QVariantList tracks = m_database->searchTracks(url.fileName(), 1);
        if (!tracks.isEmpty()) {
            qint64 trackId = tracks.first().toMap().value("id").toLongLong();
            addTrackToPlaylist(playlistId, trackId, url, tracks.first().toMap());
        } else {
            // Add anyway with minimal metadata
            QVariantMap meta;
            meta["title"] = QFileInfo(url.path()).baseName();
            meta["filePath"] = url.toString();
            addTrackToPlaylist(playlistId, -1, url, meta);
        }
    }

    return true;
}

bool PlaylistManager::exportM3U(qint64 playlistId, const QString &filePath)
{
    QVariantList tracks = getPlaylistTracks(playlistId);
    if (tracks.isEmpty()) return false;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream out(&file);
    out << "#EXTM3U\n";

    for (const QVariant &v : tracks) {
        QVariantMap track = v.toMap();
        QString title = track.value("title").toString();
        QString artist = track.value("artist").toString();
        qint64 duration = track.value("duration").toLongLong() / 1000; // seconds
        QString url = track.value("url").toString();

        out << "#EXTINF:" << duration << "," << artist << " - " << title << "\n";
        out << url << "\n";
    }

    return true;
}

bool PlaylistManager::importJSON(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QByteArray data = file.readAll();
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isNull() || !doc.isObject()) {
        return false;
    }

    QJsonObject root = doc.object();
    QString name = root.value("name").toString();
    if (name.isEmpty()) {
        name = QFileInfo(filePath).baseName();
    }

    qint64 playlistId = createPlaylist(name, root.value("description").toString());
    if (playlistId == -1) return false;

    QJsonArray tracksArray = root.value("tracks").toArray();
    for (const QJsonValue &val : tracksArray) {
        QJsonObject track = val.toObject();
        QUrl url(track.value("file_path").toString());
        qint64 trackId = track.value("trackId").toInt(-1);

        QVariantMap meta;
        for (auto it = track.constBegin(); it != track.constEnd(); ++it) {
            meta[it.key()] = it.value().toVariant();
        }

        addTrackToPlaylist(playlistId, trackId, url, meta);
    }

    return true;
}

bool PlaylistManager::exportJSON(qint64 playlistId, const QString &filePath)
{
    auto playlist = getPlaylist(playlistId);
    if (!playlist) return false;

    QVariantList tracks = getPlaylistTracks(playlistId);

    QJsonObject root;
    root["version"] = 1;
    root["name"] = playlist->name;
    root["description"] = playlist->description;
    root["created"] = playlist->created;
    root["modified"] = playlist->modified;

    QJsonArray tracksArray;
    for (const QVariant &v : tracks) {
        QVariantMap track = v.toMap();
        QJsonObject trackObj;
        for (auto it = track.constBegin(); it != track.constEnd(); ++it) {
            trackObj[it.key()] = QJsonValue::fromVariant(it.value());
        }
        tracksArray.append(trackObj);
    }
    root["tracks"] = tracksArray;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }

    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

void PlaylistManager::loadPlaylistToQueue(qint64 playlistId)
{
    QVariantList tracks = getPlaylistTracks(playlistId);
    if (tracks.isEmpty()) return;

    emit playlistTracksChanged(playlistId); // Signal for queue manager to handle
    // QueueManager should connect to this signal
}