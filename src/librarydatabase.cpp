// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "librarydatabase.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QDebug>

LibraryDatabase::LibraryDatabase(QObject *parent)
    : QObject(parent)
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    m_dbPath = dataDir + "/library.db";
}

LibraryDatabase::~LibraryDatabase()
{
    if (m_db.isOpen()) {
        m_db.close();
    }
}

bool LibraryDatabase::initialize()
{
    m_db = QSqlDatabase::addDatabase("QSQLITE", "library");
    m_db.setDatabaseName(m_dbPath);

    if (!m_db.open()) {
        qWarning() << "Failed to open library database:" << m_db.lastError().text();
        return false;
    }

    // Enable WAL mode for better concurrency
    QSqlQuery query(m_db);
    query.exec("PRAGMA journal_mode=WAL;");
    query.exec("PRAGMA synchronous=NORMAL;");
    query.exec("PRAGMA cache_size=-32768;"); // 32MB cache
    query.exec("PRAGMA temp_store=MEMORY;");

    return createTables();
}

bool LibraryDatabase::createTables()
{
    QSqlQuery query(m_db);

    // Tracks table
    if (!query.exec(R"(
        CREATE TABLE IF NOT EXISTS tracks (
            path TEXT PRIMARY KEY,
            title TEXT NOT NULL,
            artist TEXT NOT NULL,
            album TEXT NOT NULL,
            album_artist TEXT,
            duration_ms INTEGER DEFAULT 0,
            track_number INTEGER DEFAULT 0,
            disc_number INTEGER DEFAULT 0,
            year INTEGER DEFAULT 0,
            genre TEXT,
            mbid TEXT,
            cover_url TEXT,
            art_file_url TEXT,
            date_added DATETIME DEFAULT CURRENT_TIMESTAMP,
            date_modified DATETIME DEFAULT CURRENT_TIMESTAMP,
            last_played DATETIME,
            play_count INTEGER DEFAULT 0,
            rating INTEGER DEFAULT 0
        )
    )")) {
        qWarning() << "Failed to create tracks table:" << query.lastError().text();
        return false;
    }

    // Albums table (denormalized for fast album/artist views)
    if (!query.exec(R"(
        CREATE TABLE IF NOT EXISTS albums (
            album_key TEXT PRIMARY KEY,
            artist TEXT NOT NULL,
            album TEXT NOT NULL,
            year INTEGER DEFAULT 0,
            track_count INTEGER DEFAULT 0,
            total_duration_ms INTEGER DEFAULT 0,
            cover_url TEXT,
            art_file_url TEXT,
            mbid TEXT
        )
    )")) {
        qWarning() << "Failed to create albums table:" << query.lastError().text();
        return false;
    }

    // Artists table
    if (!query.exec(R"(
        CREATE TABLE IF NOT EXISTS artists (
            name TEXT PRIMARY KEY,
            track_count INTEGER DEFAULT 0,
            album_count INTEGER DEFAULT 0,
            total_duration_ms INTEGER DEFAULT 0,
            cover_url TEXT,
            art_file_url TEXT,
            mbid TEXT
        )
    )")) {
        qWarning() << "Failed to create artists table:" << query.lastError().text();
        return false;
    }

    // Settings/metadata table
    if (!query.exec(R"(
        CREATE TABLE IF NOT EXISTS settings (
            key TEXT PRIMARY KEY,
            value TEXT
        )
    )")) {
        qWarning() << "Failed to create settings table:" << query.lastError().text();
        return false;
    }

    // Indexes for performance
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_album_artist ON tracks(artist, album);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_date_added ON tracks(date_added);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_albums_artist ON albums(artist);");

    return true;
}

bool LibraryDatabase::addTrack(const QVariantMap &track)
{
    if (!track.contains("path") || track["path"].toString().isEmpty()) {
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO tracks (
            path, title, artist, album, album_artist, duration_ms,
            track_number, disc_number, year, genre, mbid,
            cover_url, art_file_url, date_modified
        ) VALUES (
            :path, :title, :artist, :album, :album_artist, :duration_ms,
            :track_number, :disc_number, :year, :genre, :mbid,
            :cover_url, :art_file_url, CURRENT_TIMESTAMP
        )
    )");

    query.bindValue(":path", track["path"]);
    query.bindValue(":title", track.value("title", ""));
    query.bindValue(":artist", track.value("artist", ""));
    query.bindValue(":album", track.value("album", ""));
    query.bindValue(":album_artist", track.value("album_artist", ""));
    query.bindValue(":duration_ms", track.value("duration_ms", 0));
    query.bindValue(":track_number", track.value("track_number", 0));
    query.bindValue(":disc_number", track.value("disc_number", 0));
    query.bindValue(":year", track.value("year", 0));
    query.bindValue(":genre", track.value("genre", ""));
    query.bindValue(":mbid", track.value("mbid", ""));
    query.bindValue(":cover_url", track.value("cover_url", ""));
    query.bindValue(":art_file_url", track.value("art_file_url", ""));

    if (!query.exec()) {
        qWarning() << "Failed to add track:" << query.lastError().text();
        return false;
    }

    // Update denormalized album/artist tables
    updateAlbumFromTrack(track);
    updateArtistFromTrack(track);

    return true;
}

bool LibraryDatabase::updateTrack(const QString &path, const QVariantMap &track)
{
    return addTrack(track); // INSERT OR REPLACE handles updates
}

bool LibraryDatabase::removeTrack(const QString &path)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM tracks WHERE path = :path");
    query.bindValue(":path", path);

    if (!query.exec()) {
        qWarning() << "Failed to remove track:" << query.lastError().text();
        return false;
    }

    // Note: We don't auto-clean albums/artists here to keep it simple
    // A vacuum/rebuild operation could be added later
    return true;
}

QVariantList LibraryDatabase::getAllTracks() const
{
    QVariantList result;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM tracks ORDER BY artist, album, track_number");

    while (query.next()) {
        QVariantMap track;
        QSqlRecord rec = query.record();
        for (int i = 0; i < rec.count(); ++i) {
            track[rec.fieldName(i)] = query.value(i);
        }
        result.append(track);
    }
    return result;
}

QVariantMap LibraryDatabase::getTrack(const QString &path) const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM tracks WHERE path = :path");
    query.bindValue(":path", path);

    if (query.exec() && query.next()) {
        QVariantMap track;
        QSqlRecord rec = query.record();
        for (int i = 0; i < rec.count(); ++i) {
            track[rec.fieldName(i)] = query.value(i);
        }
        return track;
    }
    return QVariantMap();
}

int LibraryDatabase::trackCount() const
{
    QSqlQuery query(m_db);
    query.exec("SELECT COUNT(*) FROM tracks");
    if (query.next()) {
        return query.value(0).toInt();
    }
    return 0;
}

QVariantList LibraryDatabase::getAlbums() const
{
    QVariantList result;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM albums ORDER BY artist, album");

    while (query.next()) {
        QVariantMap album;
        QSqlRecord rec = query.record();
        for (int i = 0; i < rec.count(); ++i) {
            album[rec.fieldName(i)] = query.value(i);
        }
        result.append(album);
    }
    return result;
}

QVariantList LibraryDatabase::getAlbumsByArtist(const QString &artist) const
{
    QVariantList result;
    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM albums WHERE artist = :artist ORDER BY album");
    query.bindValue(":artist", artist);
    query.exec();

    while (query.next()) {
        QVariantMap album;
        QSqlRecord rec = query.record();
        for (int i = 0; i < rec.count(); ++i) {
            album[rec.fieldName(i)] = query.value(i);
        }
        result.append(album);
    }
    return result;
}

QVariantList LibraryDatabase::getArtists() const
{
    QVariantList result;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM artists ORDER BY name");

    while (query.next()) {
        QVariantMap artist;
        QSqlRecord rec = query.record();
        for (int i = 0; i < rec.count(); ++i) {
            artist[rec.fieldName(i)] = query.value(i);
        }
        result.append(artist);
    }
    return result;
}

QVariantMap LibraryDatabase::getStatistics() const
{
    QVariantMap stats;
    QSqlQuery query(m_db);

    query.exec("SELECT COUNT(*) FROM tracks");
    if (query.next()) stats["total_tracks"] = query.value(0).toInt();

    query.exec("SELECT COUNT(*) FROM albums");
    if (query.next()) stats["total_albums"] = query.value(0).toInt();

    query.exec("SELECT COUNT(*) FROM artists");
    if (query.next()) stats["total_artists"] = query.value(0).toInt();

    query.exec("SELECT SUM(duration_ms) FROM tracks");
    if (query.next()) stats["total_duration_ms"] = query.value(0).toLongLong();

    query.exec("SELECT SUM(play_count) FROM tracks");
    if (query.next()) stats["total_plays"] = query.value(0).toInt();

    return stats;
}

bool LibraryDatabase::clearCache()
{
    QSqlQuery query(m_db);
    return query.exec("DELETE FROM tracks; DELETE FROM albums; DELETE FROM artists;");
}

QDateTime LibraryDatabase::lastScanTime() const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT value FROM settings WHERE key = 'last_scan_time'");
    if (query.exec() && query.next()) {
        return QDateTime::fromString(query.value(0).toString(), Qt::ISODate);
    }
    return QDateTime();
}

void LibraryDatabase::setLastScanTime(const QDateTime &time)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO settings (key, value) VALUES ('last_scan_time', :value)");
    query.bindValue(":value", time.toString(Qt::ISODate));
    query.exec();
}

void LibraryDatabase::updateAlbumFromTrack(const QVariantMap &track)
{
    const QString artist = track.value("artist", "").toString();
    const QString album = track.value("album", "").toString();
    if (artist.isEmpty() || album.isEmpty()) return;

    const QString albumKey = generateAlbumKey(artist, album);
    const qint64 duration = track.value("duration_ms", 0).toLongLong();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO albums (album_key, artist, album, track_count, total_duration_ms, cover_url, art_file_url, mbid, year)
        VALUES (:album_key, :artist, :album, 1, :duration, :cover_url, :art_file_url, :mbid, :year)
        ON CONFLICT(album_key) DO UPDATE SET
            track_count = track_count + 1,
            total_duration_ms = total_duration_ms + :duration,
            cover_url = COALESCE(:cover_url, cover_url),
            art_file_url = COALESCE(:art_file_url, art_file_url),
            mbid = COALESCE(:mbid, mbid),
            year = COALESCE(:year, year)
    )");

    query.bindValue(":album_key", albumKey);
    query.bindValue(":artist", artist);
    query.bindValue(":album", album);
    query.bindValue(":duration", duration);
    query.bindValue(":cover_url", track.value("cover_url", ""));
    query.bindValue(":art_file_url", track.value("art_file_url", ""));
    query.bindValue(":mbid", track.value("mbid", ""));
    query.bindValue(":year", track.value("year", 0));

    query.exec();
}

void LibraryDatabase::updateArtistFromTrack(const QVariantMap &track)
{
    const QString artist = track.value("artist", "").toString();
    if (artist.isEmpty()) return;

    const qint64 duration = track.value("duration_ms", 0).toLongLong();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO artists (name, track_count, total_duration_ms, cover_url, art_file_url, mbid)
        VALUES (:name, 1, :duration, :cover_url, :art_file_url, :mbid)
        ON CONFLICT(name) DO UPDATE SET
            track_count = track_count + 1,
            total_duration_ms = total_duration_ms + :duration,
            cover_url = COALESCE(:cover_url, cover_url),
            art_file_url = COALESCE(:art_file_url, art_file_url),
            mbid = COALESCE(:mbid, mbid)
    )");

    query.bindValue(":name", track.value("artist", ""));
    query.bindValue(":duration", duration);
    query.bindValue(":cover_url", track.value("cover_url", ""));
    query.bindValue(":art_file_url", track.value("art_file_url", ""));
    query.bindValue(":mbid", track.value("mbid", ""));

    query.exec();
}

QString LibraryDatabase::generateAlbumKey(const QString &artist, const QString &album)
{
    return artist + "\x1F" + album;
}

void LibraryDatabase::saveLibraryToDatabase(class PlaylistModel *playlist)
{
    if (!playlist) return;
    
    QSqlQuery query(m_db);
    query.exec("BEGIN TRANSACTION");
    
    for (int row = 0; row < playlist->count(); ++row) {
        const Track *track = playlist->trackAt(row);
        if (!track) continue;
        
        QVariantMap trackMap;
        trackMap["path"] = track->path;
        trackMap["title"] = track->title;
        trackMap["artist"] = track->artist;
        trackMap["album"] = track->album;
        trackMap["duration_ms"] = track->durationMs;
        trackMap["cover_url"] = track->coverUrl.toString();
        trackMap["art_file_url"] = track->artFileUrl.toString();
        
        addTrack(trackMap);
    }
    
    query.exec("COMMIT");
    setLastScanTime(QDateTime::currentDateTime());
}