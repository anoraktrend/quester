#include "librarydatabase.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QDateTime>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>

LibraryDatabase::LibraryDatabase(QObject *parent)
    : QObject(parent)
{
}

LibraryDatabase::~LibraryDatabase()
{
    close();
}

bool LibraryDatabase::initialize(const QString &dbPath)
{
    QMutexLocker locker(&m_mutex);

    if (dbPath.isEmpty()) {
        QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir dir(dataDir);
        if (!dir.exists()) {
            dir.mkpath(".");
        }
        m_dbPath = dataDir + "/library.db";
    } else {
        m_dbPath = dbPath;
    }

    m_db = QSqlDatabase::addDatabase("QSQLITE", "library_connection");
    m_db.setDatabaseName(m_dbPath);

    if (!m_db.open()) {
        qCritical() << "Failed to open database:" << m_db.lastError().text();
        emit databaseError(m_db.lastError().text());
        return false;
    }

    // Enable WAL mode for better concurrency
    QSqlQuery query(m_db);
    query.exec("PRAGMA journal_mode=WAL;");
    query.exec("PRAGMA synchronous=NORMAL;");
    query.exec("PRAGMA cache_size=-32768;"); // 32MB cache
    query.exec("PRAGMA temp_store=MEMORY;");
    query.exec("PRAGMA foreign_keys=ON;");
    // The scanner's background connection writes concurrently — wait for the
    // lock instead of failing the write (and dropping a track) instantly.
    query.exec("PRAGMA busy_timeout=5000;");

    createTables();
    runMigrations();
    createIndexes();
    createViews();

    // Get schema version
    query.exec("PRAGMA user_version;");
    if (query.next()) {
        m_schemaVersion = query.value(0).toInt();
    }

    qInfo() << "Library database initialized at" << m_dbPath << "schema version" << m_schemaVersion;
    return true;
}

void LibraryDatabase::close()
{
    QMutexLocker locker(&m_mutex);
    if (m_db.isOpen()) {
        m_db.close();
    }
    QSqlDatabase::removeDatabase("library_connection");
}

int LibraryDatabase::schemaVersion() const
{
    return m_schemaVersion;
}

void LibraryDatabase::createTables()
{
    QSqlQuery query(m_db);

    // Tracks table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS tracks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            file_path TEXT UNIQUE,
            file_hash BLOB,
            file_size INTEGER DEFAULT 0,
            file_mtime INTEGER DEFAULT 0,

            title TEXT NOT NULL DEFAULT '',
            artist TEXT NOT NULL DEFAULT '',
            album TEXT NOT NULL DEFAULT '',
            duration INTEGER NOT NULL DEFAULT 0,
            track_number INTEGER DEFAULT 0,
            disc_number INTEGER DEFAULT 0,
            year INTEGER DEFAULT 0,

            album_artist TEXT DEFAULT '',
            composer TEXT DEFAULT '',
            genre TEXT DEFAULT '',
            bpm INTEGER DEFAULT 0,

            lyrics TEXT DEFAULT '',
            replaygain_track_gain REAL,
            replaygain_track_peak REAL,
            replaygain_album_gain REAL,
            replaygain_album_peak REAL,

            musicbrainz_trackid TEXT,
            musicbrainz_artistid TEXT,
            musicbrainz_albumid TEXT,
            musicbrainz_albumartistid TEXT,
            musicbrainz_releasegroupid TEXT,
            musicbrainz_workid TEXT,
            acoustid_fingerprint TEXT,
            acoustid_id TEXT,

            cover_art_path TEXT,
            cover_art_mime TEXT,
            cover_art_width INTEGER DEFAULT 0,
            cover_art_height INTEGER DEFAULT 0,
            has_embedded_art BOOLEAN DEFAULT 0,

            play_count INTEGER DEFAULT 0,
            last_played INTEGER DEFAULT 0,
            skip_count INTEGER DEFAULT 0,
            rating INTEGER DEFAULT 0,

            date_added INTEGER NOT NULL,
            date_modified INTEGER NOT NULL,

            jellyfin_id TEXT UNIQUE,
            jellyfin_server TEXT
        );
    )");

    query.exec(R"(
        CREATE TABLE IF NOT EXISTS track_audio_features (
            file_path TEXT PRIMARY KEY NOT NULL,
            source_mtime INTEGER NOT NULL,
            analyzer_version INTEGER NOT NULL,
            features_json TEXT NOT NULL
        );
    )");

    // Scan state table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS scan_state (
            directory TEXT PRIMARY KEY,
            last_scanned INTEGER DEFAULT 0,
            last_mtime INTEGER DEFAULT 0,
            file_count INTEGER DEFAULT 0,
            status TEXT DEFAULT 'partial'
        );
    )");

    // Playlists table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS playlists (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT UNIQUE NOT NULL,
            description TEXT DEFAULT '',
            created INTEGER NOT NULL,
            modified INTEGER NOT NULL
        );
    )");

    // Playlist tracks table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS playlist_tracks (
            playlist_id INTEGER NOT NULL,
            track_id INTEGER NOT NULL,
            position INTEGER NOT NULL,
            PRIMARY KEY (playlist_id, track_id),
            FOREIGN KEY (playlist_id) REFERENCES playlists(id) ON DELETE CASCADE,
            FOREIGN KEY (track_id) REFERENCES tracks(id) ON DELETE CASCADE
        );
    )");

    // Check for migration from old schema (add missing columns)
    QSqlQuery checkQuery(m_db);
    checkQuery.exec("PRAGMA table_info(tracks);");
    QStringList existingColumns;
    while (checkQuery.next()) {
        existingColumns << checkQuery.value(1).toString();
    }

    // Add missing columns if needed (for migrations)
    QStringList requiredColumns = {
        "file_hash BLOB",
        "file_size INTEGER DEFAULT 0",
        "file_mtime INTEGER DEFAULT 0",
        "album_artist TEXT DEFAULT ''",
        "composer TEXT DEFAULT ''",
        "genre TEXT DEFAULT ''",
        "bpm INTEGER DEFAULT 0",
        "lyrics TEXT DEFAULT ''",
        "replaygain_track_gain REAL",
        "replaygain_track_peak REAL",
        "replaygain_album_gain REAL",
        "replaygain_album_peak REAL",
        "musicbrainz_trackid TEXT",
        "musicbrainz_artistid TEXT",
        "musicbrainz_albumid TEXT",
        "musicbrainz_albumartistid TEXT",
        "musicbrainz_releasegroupid TEXT",
        "musicbrainz_workid TEXT",
        "acoustid_fingerprint TEXT",
        "acoustid_id TEXT",
        "cover_art_path TEXT",
        "cover_art_mime TEXT",
        "cover_art_width INTEGER DEFAULT 0",
        "cover_art_height INTEGER DEFAULT 0",
        "has_embedded_art BOOLEAN DEFAULT 0",
        "play_count INTEGER DEFAULT 0",
        "last_played INTEGER DEFAULT 0",
        "skip_count INTEGER DEFAULT 0",
        "rating INTEGER DEFAULT 0",
        "date_added INTEGER NOT NULL DEFAULT 0",
        "date_modified INTEGER NOT NULL DEFAULT 0"
    };

    for (const QString &col : requiredColumns) {
        QString colName = col.section(' ', 0, 0);
        if (!existingColumns.contains(colName, Qt::CaseInsensitive)) {
            QString alterSql = QString("ALTER TABLE tracks ADD COLUMN %1;").arg(col);
            if (!query.exec(alterSql)) {
                qWarning() << "Failed to add column" << colName << ":" << query.lastError().text();
            } else {
                qInfo() << "Added missing column:" << colName;
            }
        }
    }
}

void LibraryDatabase::createIndexes()
{
    QSqlQuery query(m_db);

    QStringList indexes = {
        "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_artist_album ON tracks(artist, album);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_album_artist ON tracks(album_artist);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_title ON tracks(title);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_year ON tracks(year);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_genre ON tracks(genre);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_mb_trackid ON tracks(musicbrainz_trackid);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_mb_artistid ON tracks(musicbrainz_artistid);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_mb_albumid ON tracks(musicbrainz_albumid);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_added ON tracks(date_added);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_played ON tracks(last_played);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_rating ON tracks(rating);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_file_hash ON tracks(file_hash);",
        "CREATE INDEX IF NOT EXISTS idx_tracks_file_mtime ON tracks(file_mtime);"
    };

    for (const QString &sql : indexes) {
        if (!query.exec(sql)) {
            qWarning() << "Failed to create index:" << query.lastError().text();
        }
    }
}

void LibraryDatabase::createViews()
{
    QSqlQuery query(m_db);

    // Artists view
    query.exec(R"(
        CREATE VIEW IF NOT EXISTS artists AS
        SELECT
            artist,
            musicbrainz_artistid,
            COUNT(DISTINCT album) as album_count,
            COUNT(*) as track_count,
            MIN(year) as first_year,
            MAX(year) as last_year,
            COUNT(*) = SUM(CASE WHEN file_path IS NULL THEN 1 ELSE 0 END) as jellyfin_only
        FROM tracks
        WHERE artist != ''
        GROUP BY artist, musicbrainz_artistid;
    )");

    // Albums view
    query.exec("DROP VIEW IF EXISTS albums;");
    query.exec(R"(
        CREATE VIEW albums AS
        SELECT
            album,
            artist,
            album_artist,
            musicbrainz_albumid,
            musicbrainz_albumartistid,
            year,
            COUNT(*) as track_count,
            SUM(duration) as total_duration,
            MAX(cover_art_path) as cover_art_path,
            MIN(file_path) as file_path,
            MIN(id) as track_id,
            COUNT(*) = SUM(CASE WHEN file_path IS NULL THEN 1 ELSE 0 END) as jellyfin_only
        FROM tracks
        WHERE album != ''
        GROUP BY album, artist, album_artist, musicbrainz_albumid, year;
    )");

    // Genres view
    query.exec(R"(
        CREATE VIEW IF NOT EXISTS genres AS
        SELECT
            genre,
            COUNT(*) as track_count,
            COUNT(*) = SUM(CASE WHEN file_path IS NULL THEN 1 ELSE 0 END) as jellyfin_only
        FROM tracks
        WHERE genre != ''
        GROUP BY genre;
    )");
}

void LibraryDatabase::runMigrations()
{
    QSqlQuery query(m_db);
    if (!query.exec("PRAGMA user_version") || !query.next()) {
        qWarning() << "Failed to read library schema version:" << query.lastError().text();
        return;
    }

    const int oldVersion = query.value(0).toInt();
    if (oldVersion < 2 && !query.exec("UPDATE tracks SET disc_number = -1")) {
        qWarning() << "Failed to mark tracks for disc-number metadata refresh:"
                   << query.lastError().text();
        return;
    }

    // v3: file_path becomes nullable and the jellyfin identity columns are
    // added. SQLite cannot ALTER a column constraint, so the table is rebuilt
    // with foreign keys OFF (the playlist_tracks FK survives: it is declared
    // against the table name "tracks", which exists again after the rename).
    if (oldVersion < 3) {
        bool hasJellyfinColumns = false;
        if (query.exec("PRAGMA table_info(tracks)")) {
            while (query.next()) {
                if (query.value("name").toString() == QLatin1String("jellyfin_id")) {
                    hasJellyfinColumns = true;
                    break;
                }
            }
        }
        query.finish();

        if (!hasJellyfinColumns) {
            // The artists/albums/genres views reference tracks — DROP TABLE
            // leaves them dangling and the rename's schema reparse then fails
            // with "error in view …". Drop them; createViews() (called right
            // after this migration) recreates them against the new table.
            query.exec("DROP VIEW IF EXISTS albums;");
            query.exec("DROP VIEW IF EXISTS artists;");
            query.exec("DROP VIEW IF EXISTS genres;");
            query.exec("PRAGMA foreign_keys = OFF;");
            if (!query.exec("BEGIN IMMEDIATE;")) {
                qWarning() << "Failed to begin v3 migration:" << query.lastError().text();
                query.exec("PRAGMA foreign_keys = ON;");
                return;
            }

            const bool rebuilt =
                query.exec(R"(
                    CREATE TABLE tracks_new (
                        id INTEGER PRIMARY KEY AUTOINCREMENT,
                        file_path TEXT UNIQUE,
                        file_hash BLOB,
                        file_size INTEGER DEFAULT 0,
                        file_mtime INTEGER DEFAULT 0,
                        title TEXT NOT NULL DEFAULT '',
                        artist TEXT NOT NULL DEFAULT '',
                        album TEXT NOT NULL DEFAULT '',
                        duration INTEGER NOT NULL DEFAULT 0,
                        track_number INTEGER DEFAULT 0,
                        disc_number INTEGER DEFAULT 0,
                        year INTEGER DEFAULT 0,
                        album_artist TEXT DEFAULT '',
                        composer TEXT DEFAULT '',
                        genre TEXT DEFAULT '',
                        bpm INTEGER DEFAULT 0,
                        lyrics TEXT DEFAULT '',
                        replaygain_track_gain REAL,
                        replaygain_track_peak REAL,
                        replaygain_album_gain REAL,
                        replaygain_album_peak REAL,
                        musicbrainz_trackid TEXT,
                        musicbrainz_artistid TEXT,
                        musicbrainz_albumid TEXT,
                        musicbrainz_albumartistid TEXT,
                        musicbrainz_releasegroupid TEXT,
                        musicbrainz_workid TEXT,
                        acoustid_fingerprint TEXT,
                        acoustid_id TEXT,
                        cover_art_path TEXT,
                        cover_art_mime TEXT,
                        cover_art_width INTEGER DEFAULT 0,
                        cover_art_height INTEGER DEFAULT 0,
                        has_embedded_art BOOLEAN DEFAULT 0,
                        play_count INTEGER DEFAULT 0,
                        last_played INTEGER DEFAULT 0,
                        skip_count INTEGER DEFAULT 0,
                        rating INTEGER DEFAULT 0,
                        date_added INTEGER NOT NULL,
                        date_modified INTEGER NOT NULL,
                        jellyfin_id TEXT UNIQUE,
                        jellyfin_server TEXT
                    );
                )")
                && query.exec(R"(
                    INSERT INTO tracks_new (
                        id, file_path, file_hash, file_size, file_mtime,
                        title, artist, album, duration, track_number, disc_number, year,
                        album_artist, composer, genre, bpm, lyrics,
                        replaygain_track_gain, replaygain_track_peak,
                        replaygain_album_gain, replaygain_album_peak,
                        musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
                        musicbrainz_albumartistid, musicbrainz_releasegroupid, musicbrainz_workid,
                        acoustid_fingerprint, acoustid_id,
                        cover_art_path, cover_art_mime, cover_art_width, cover_art_height,
                        has_embedded_art, play_count, last_played, skip_count, rating,
                        date_added, date_modified
                    )
                    SELECT
                        id, file_path, file_hash, file_size, file_mtime,
                        title, artist, album, duration, track_number, disc_number, year,
                        album_artist, composer, genre, bpm, lyrics,
                        replaygain_track_gain, replaygain_track_peak,
                        replaygain_album_gain, replaygain_album_peak,
                        musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
                        musicbrainz_albumartistid, musicbrainz_releasegroupid, musicbrainz_workid,
                        acoustid_fingerprint, acoustid_id,
                        cover_art_path, cover_art_mime, cover_art_width, cover_art_height,
                        has_embedded_art, play_count, last_played, skip_count, rating,
                        date_added, date_modified
                    FROM tracks;
                )")
                && query.exec("DROP TABLE tracks;")
                && query.exec("ALTER TABLE tracks_new RENAME TO tracks;");

            if (!rebuilt) {
                qWarning() << "Failed to rebuild tracks table for schema v3:"
                           << query.lastError().text();
                query.exec("ROLLBACK;");
                query.exec("PRAGMA foreign_keys = ON;");
                return;
            }

            if (!query.exec("COMMIT;")) {
                qWarning() << "Failed to commit v3 migration:" << query.lastError().text();
                query.exec("ROLLBACK;");
                query.exec("PRAGMA foreign_keys = ON;");
                return;
            }

            // The rebuild orphaned every index — recreate them.
            createIndexes();

            QSqlQuery fkCheck(m_db);
            if (fkCheck.exec("PRAGMA foreign_key_check;") && fkCheck.next()) {
                qWarning() << "Foreign key violations detected after v3 migration";
            }
            query.exec("PRAGMA foreign_keys = ON;");
        }
    }

    if (!query.exec(QString("PRAGMA user_version = %1;").arg(CURRENT_SCHEMA_VERSION))) {
        qWarning() << "Failed to update library schema version:" << query.lastError().text();
        return;
    }
    m_schemaVersion = CURRENT_SCHEMA_VERSION;
}

LibraryDatabase::Track LibraryDatabase::trackFromQuery(const QSqlQuery &query) const
{
    Track track;
    track.id = query.value("id").toLongLong();
    track.filePath = query.value("file_path").toString();
    track.fileHash = query.value("file_hash").toByteArray();
    track.fileSize = query.value("file_size").toLongLong();
    track.fileMtime = query.value("file_mtime").toLongLong();

    track.title = query.value("title").toString();
    track.artist = query.value("artist").toString();
    track.album = query.value("album").toString();
    track.duration = query.value("duration").toLongLong();
    track.trackNumber = query.value("track_number").toInt();
    track.discNumber = query.value("disc_number").toInt();
    track.year = query.value("year").toInt();

    track.albumArtist = query.value("album_artist").toString();
    track.composer = query.value("composer").toString();
    track.genre = query.value("genre").toString();
    track.bpm = query.value("bpm").toInt();

    track.lyrics = query.value("lyrics").toString();
    track.replayGainTrackGain = query.value("replaygain_track_gain").toDouble();
    track.replayGainTrackPeak = query.value("replaygain_track_peak").toDouble();
    track.replayGainAlbumGain = query.value("replaygain_album_gain").toDouble();
    track.replayGainAlbumPeak = query.value("replaygain_album_peak").toDouble();

    track.musicBrainzTrackId = query.value("musicbrainz_trackid").toString();
    track.musicBrainzArtistId = query.value("musicbrainz_artistid").toString();
    track.musicBrainzAlbumId = query.value("musicbrainz_albumid").toString();
    track.musicBrainzAlbumArtistId = query.value("musicbrainz_albumartistid").toString();
    track.musicBrainzReleaseGroupId = query.value("musicbrainz_releasegroupid").toString();
    track.musicBrainzWorkId = query.value("musicbrainz_workid").toString();
    track.acoustIdFingerprint = query.value("acoustid_fingerprint").toString();
    track.acoustIdId = query.value("acoustid_id").toString();

    track.coverArtPath = query.value("cover_art_path").toString();
    track.coverArtMime = query.value("cover_art_mime").toString();
    track.coverArtWidth = query.value("cover_art_width").toInt();
    track.coverArtHeight = query.value("cover_art_height").toInt();
    track.hasEmbeddedArt = query.value("has_embedded_art").toBool();

    track.playCount = query.value("play_count").toInt();
    track.lastPlayed = query.value("last_played").toLongLong();
    track.skipCount = query.value("skip_count").toInt();
    track.rating = query.value("rating").toInt();

    track.dateAdded = query.value("date_added").toLongLong();
    track.dateModified = query.value("date_modified").toLongLong();

    track.jellyfinId = query.value("jellyfin_id").toString();
    track.jellyfinServer = query.value("jellyfin_server").toString();

    return track;
}

QVariantMap LibraryDatabase::trackToMap(const Track &track) const
{
    QVariantMap map;
    map["id"] = track.id;
    map["filePath"] = track.filePath;
    map["fileHash"] = track.fileHash.toHex();
    map["fileSize"] = track.fileSize;
    map["fileMtime"] = track.fileMtime;

    map["title"] = track.title;
    map["artist"] = track.artist;
    map["album"] = track.album;
    map["duration"] = track.duration;
    map["trackNumber"] = track.trackNumber;
    map["discNumber"] = track.discNumber;
    map["year"] = track.year;

    map["albumArtist"] = track.albumArtist;
    map["composer"] = track.composer;
    map["genre"] = track.genre;
    map["bpm"] = track.bpm;

    map["lyrics"] = track.lyrics;
    map["replayGainTrackGain"] = track.replayGainTrackGain;
    map["replayGainTrackPeak"] = track.replayGainTrackPeak;
    map["replayGainAlbumGain"] = track.replayGainAlbumGain;
    map["replayGainAlbumPeak"] = track.replayGainAlbumPeak;

    map["musicBrainzTrackId"] = track.musicBrainzTrackId;
    map["musicBrainzArtistId"] = track.musicBrainzArtistId;
    map["musicBrainzAlbumId"] = track.musicBrainzAlbumId;
    map["musicBrainzAlbumArtistId"] = track.musicBrainzAlbumArtistId;
    map["musicBrainzReleaseGroupId"] = track.musicBrainzReleaseGroupId;
    map["musicBrainzWorkId"] = track.musicBrainzWorkId;
    map["acoustIdFingerprint"] = track.acoustIdFingerprint;
    map["acoustIdId"] = track.acoustIdId;

    map["coverArtPath"] = track.coverArtPath;
    map["coverArtMime"] = track.coverArtMime;
    map["coverArtWidth"] = track.coverArtWidth;
    map["coverArtHeight"] = track.coverArtHeight;
    map["hasEmbeddedArt"] = track.hasEmbeddedArt;

    map["playCount"] = track.playCount;
    map["lastPlayed"] = track.lastPlayed;
    map["skipCount"] = track.skipCount;
    map["rating"] = track.rating;

    map["dateAdded"] = track.dateAdded;
    map["dateModified"] = track.dateModified;

    map["jellyfinId"] = track.jellyfinId;
    map["jellyfinServer"] = track.jellyfinServer;
    // What QueueManager plays: the local file when present, otherwise the
    // Jellyfin stream of the mapped item.
    if (!track.filePath.isEmpty()) {
        map["playbackUrl"] = QUrl::fromLocalFile(track.filePath).toString();
    } else if (!track.jellyfinId.isEmpty()) {
        map["playbackUrl"] = QStringLiteral("jellyfin://") + track.jellyfinId;
    } else {
        map["playbackUrl"] = QString();
    }

    return map;
}

QVariantMap LibraryDatabase::artistToMap(const Artist &artist) const
{
    QVariantMap map;
    map["name"] = artist.name;
    map["musicBrainzId"] = artist.musicBrainzId;
    map["albumCount"] = artist.albumCount;
    map["trackCount"] = artist.trackCount;
    map["firstYear"] = artist.firstYear;
    map["lastYear"] = artist.lastYear;
    return map;
}

QVariantMap LibraryDatabase::albumToMap(const Album &album) const
{
    QVariantMap map;
    map["name"] = album.name;
    map["artist"] = album.artist;
    map["albumArtist"] = album.albumArtist;
    map["musicBrainzId"] = album.musicBrainzId;
    map["musicBrainzAlbumArtistId"] = album.musicBrainzAlbumArtistId;
    map["year"] = album.year;
    map["trackCount"] = album.trackCount;
    map["totalDuration"] = album.totalDuration;
    map["coverArtPath"] = album.coverArtPath;
    return map;
}

std::optional<qint64> LibraryDatabase::upsertTrack(const Track &track)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);

    // Check if track exists
    query.prepare("SELECT id FROM tracks WHERE file_path = ?");
    query.addBindValue(track.filePath);
    if (!query.exec()) {
        qWarning() << "Failed to check existing track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return std::nullopt;
    }

    qint64 trackId = -1;
    bool isNew = false;
    qint64 now = QDateTime::currentSecsSinceEpoch();

    if (query.next()) {
        trackId = query.value(0).toLongLong();
    } else {
        isNew = true;
    }

    if (isNew) {
        // Insert new track
        query.prepare(R"(
            INSERT INTO tracks (
                file_path, file_hash, file_size, file_mtime,
                title, artist, album, duration, track_number, disc_number, year,
                album_artist, composer, genre, bpm,
                lyrics, replaygain_track_gain, replaygain_track_peak,
                replaygain_album_gain, replaygain_album_peak,
                musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
                musicbrainz_albumartistid, musicbrainz_releasegroupid, musicbrainz_workid,
                acoustid_fingerprint, acoustid_id,
                cover_art_path, cover_art_mime, cover_art_width, cover_art_height, has_embedded_art,
                play_count, last_played, skip_count, rating,
                date_added, date_modified,
                jellyfin_id, jellyfin_server
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        )");

        query.addBindValue(track.filePath);
        query.addBindValue(track.fileHash);
        query.addBindValue(track.fileSize);
        query.addBindValue(track.fileMtime);
        query.addBindValue(track.title);
        query.addBindValue(track.artist);
        query.addBindValue(track.album);
        query.addBindValue(track.duration);
        query.addBindValue(track.trackNumber);
        query.addBindValue(track.discNumber);
        query.addBindValue(track.year);
        query.addBindValue(track.albumArtist);
        query.addBindValue(track.composer);
        query.addBindValue(track.genre);
        query.addBindValue(track.bpm);
        query.addBindValue(track.lyrics);
        query.addBindValue(track.replayGainTrackGain);
        query.addBindValue(track.replayGainTrackPeak);
        query.addBindValue(track.replayGainAlbumGain);
        query.addBindValue(track.replayGainAlbumPeak);
        query.addBindValue(track.musicBrainzTrackId);
        query.addBindValue(track.musicBrainzArtistId);
        query.addBindValue(track.musicBrainzAlbumId);
        query.addBindValue(track.musicBrainzAlbumArtistId);
        query.addBindValue(track.musicBrainzReleaseGroupId);
        query.addBindValue(track.musicBrainzWorkId);
        query.addBindValue(track.acoustIdFingerprint);
        query.addBindValue(track.acoustIdId);
        query.addBindValue(track.coverArtPath);
        query.addBindValue(track.coverArtMime);
        query.addBindValue(track.coverArtWidth);
        query.addBindValue(track.coverArtHeight);
        query.addBindValue(track.hasEmbeddedArt);
        query.addBindValue(track.playCount);
        query.addBindValue(track.lastPlayed);
        query.addBindValue(track.skipCount);
        query.addBindValue(track.rating);
        query.addBindValue(now);
        query.addBindValue(now);
        // Absent jellyfin identity binds as NULL — never as '' (both columns
        // are UNIQUE and two empty strings would collide).
        query.addBindValue(track.jellyfinId.isEmpty() ? QVariant() : track.jellyfinId);
        query.addBindValue(track.jellyfinServer.isEmpty() ? QVariant() : track.jellyfinServer);
    } else {
        // Update existing track
        query.prepare(R"(
            UPDATE tracks SET
                file_hash = ?, file_size = ?, file_mtime = ?,
                title = ?, artist = ?, album = ?, duration = ?, track_number = ?, disc_number = ?, year = ?,
                album_artist = ?, composer = ?, genre = ?, bpm = ?,
                lyrics = ?, replaygain_track_gain = ?, replaygain_track_peak = ?,
                replaygain_album_gain = ?, replaygain_album_peak = ?,
                musicbrainz_trackid = ?, musicbrainz_artistid = ?, musicbrainz_albumid = ?,
                musicbrainz_albumartistid = ?, musicbrainz_releasegroupid = ?, musicbrainz_workid = ?,
                acoustid_fingerprint = ?, acoustid_id = ?,
                cover_art_path = ?, cover_art_mime = ?, cover_art_width = ?, cover_art_height = ?, has_embedded_art = ?,
                date_modified = ?,
                jellyfin_id = COALESCE(?, jellyfin_id),
                jellyfin_server = COALESCE(?, jellyfin_server)
            WHERE id = ?
        )");

        query.addBindValue(track.fileHash);
        query.addBindValue(track.fileSize);
        query.addBindValue(track.fileMtime);
        query.addBindValue(track.title);
        query.addBindValue(track.artist);
        query.addBindValue(track.album);
        query.addBindValue(track.duration);
        query.addBindValue(track.trackNumber);
        query.addBindValue(track.discNumber);
        query.addBindValue(track.year);
        query.addBindValue(track.albumArtist);
        query.addBindValue(track.composer);
        query.addBindValue(track.genre);
        query.addBindValue(track.bpm);
        query.addBindValue(track.lyrics);
        query.addBindValue(track.replayGainTrackGain);
        query.addBindValue(track.replayGainTrackPeak);
        query.addBindValue(track.replayGainAlbumGain);
        query.addBindValue(track.replayGainAlbumPeak);
        query.addBindValue(track.musicBrainzTrackId);
        query.addBindValue(track.musicBrainzArtistId);
        query.addBindValue(track.musicBrainzAlbumId);
        query.addBindValue(track.musicBrainzAlbumArtistId);
        query.addBindValue(track.musicBrainzReleaseGroupId);
        query.addBindValue(track.musicBrainzWorkId);
        query.addBindValue(track.acoustIdFingerprint);
        query.addBindValue(track.acoustIdId);
        query.addBindValue(track.coverArtPath);
        query.addBindValue(track.coverArtMime);
        query.addBindValue(track.coverArtWidth);
        query.addBindValue(track.coverArtHeight);
        query.addBindValue(track.hasEmbeddedArt);
        query.addBindValue(now);
        // COALESCE keeps the stored jellyfin identity when the incoming track
        // carries none — rescans of local files must never clear a mapping.
        query.addBindValue(track.jellyfinId.isEmpty() ? QVariant() : track.jellyfinId);
        query.addBindValue(track.jellyfinServer.isEmpty() ? QVariant() : track.jellyfinServer);
        query.addBindValue(trackId);
    }

    if (!query.exec()) {
        qWarning() << "Failed to upsert track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return std::nullopt;
    }

    if (isNew) {
        trackId = query.lastInsertId().toLongLong();
        emit trackAdded(trackId, trackToMap(track));
    } else {
        emit trackUpdated(trackId, trackToMap(track));
    }

    return trackId;
}

std::optional<LibraryDatabase::Track> LibraryDatabase::getTrack(qint64 id) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM tracks WHERE id = ?");
    query.addBindValue(id);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    return trackFromQuery(query);
}

std::optional<LibraryDatabase::Track> LibraryDatabase::getTrackByPath(const QString &filePath) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM tracks WHERE file_path = ?");
    query.addBindValue(filePath);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    return trackFromQuery(query);
}

bool LibraryDatabase::removeTrack(const QString &filePath)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);

    // A mapped row (file_path + jellyfin_id) whose file is gone demotes to
    // streaming — the remote copy keeps the track alive, history intact.
    // Pure-local rows are deleted as before.
    query.prepare("SELECT jellyfin_id FROM tracks WHERE file_path = ?");
    query.addBindValue(filePath);
    if (!query.exec()) {
        qWarning() << "Failed to check track for removal:" << query.lastError().text();
        return false;
    }
    const bool hasJellyfinIdentity = query.next()
        && !query.value(0).toString().isEmpty();

    if (hasJellyfinIdentity) {
        query.prepare("UPDATE tracks SET file_path = NULL, file_hash = NULL,"
                      " file_size = 0, file_mtime = 0 WHERE file_path = ?");
        query.addBindValue(filePath);
        if (!query.exec()) {
            qWarning() << "Failed to demote mapped track:" << query.lastError().text();
            emit databaseError(query.lastError().text());
            return false;
        }
        if (query.numRowsAffected() > 0) {
            emit libraryChanged();
            return true;
        }
        return false;
    }

    query.prepare("DELETE FROM tracks WHERE file_path = ?");
    query.addBindValue(filePath);

    if (!query.exec()) {
        qWarning() << "Failed to remove track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return false;
    }

    if (query.numRowsAffected() > 0) {
        emit trackRemoved(filePath);
        return true;
    }

    return false;
}

int LibraryDatabase::removeTracksNotInPaths(const QStringList &paths)
{
    QMutexLocker locker(&m_mutex);

    if (paths.isEmpty()) {
        return 0;
    }

    // Build IN clause
    QStringList placeholders;
    for (int i = 0; i < paths.size(); ++i) {
        placeholders << "?";
    }

    QSqlQuery query(m_db);

    // Rows carrying a Jellyfin identity are NEVER deleted by the scanner: a
    // vanished file only demotes the row to streaming (the remote copy still
    // exists — history and mapping survive).
    query.prepare(QString("UPDATE tracks SET file_path = NULL, file_hash = NULL,"
                          " file_size = 0, file_mtime = 0"
                          " WHERE jellyfin_id IS NOT NULL AND file_path IS NOT NULL"
                          " AND file_path NOT IN (%1)")
                      .arg(placeholders.join(",")));
    for (const QString &path : paths) {
        query.addBindValue(path);
    }
    if (!query.exec()) {
        qWarning() << "Failed to demote vanished jellyfin tracks:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return 0;
    }

    query.prepare(QString("DELETE FROM tracks WHERE jellyfin_id IS NULL"
                          " AND file_path NOT IN (%1)")
                      .arg(placeholders.join(",")));
    for (const QString &path : paths) {
        query.addBindValue(path);
    }

    if (!query.exec()) {
        qWarning() << "Failed to remove tracks not in paths:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return 0;
    }

    return query.numRowsAffected();
}

std::optional<LibraryDatabase::Track> LibraryDatabase::getTrackByJellyfinId(
    const QString &jellyfinId) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM tracks WHERE jellyfin_id = ?");
    query.addBindValue(jellyfinId);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    return trackFromQuery(query);
}

std::optional<qint64> LibraryDatabase::findLocalTrackForJellyfinItem(
    const QString &title, const QString &album, const QString &albumArtist,
    const QString &artist, int trackNumber, const QString &musicBrainzTrackId) const
{
    QMutexLocker locker(&m_mutex);
    return findLocalTrackForJellyfinItemUnlocked(title, album, albumArtist, artist, trackNumber,
                                                 musicBrainzTrackId);
}

QString LibraryDatabase::normalizeMatchKey(const QString &value)
{
    return value.trimmed().toCaseFolded();
}

QString LibraryDatabase::artistMatchKey(const QString &albumArtist, const QString &artist)
{
    const QString key = albumArtist.trimmed();
    return key.isEmpty() ? artist.trimmed() : key;
}

LibraryDatabase::LocalTrackMatchIndex LibraryDatabase::buildLocalTrackMatchIndex() const
{
    QMutexLocker locker(&m_mutex);
    return buildLocalTrackMatchIndexUnlocked();
}

LibraryDatabase::LocalTrackMatchIndex LibraryDatabase::buildLocalTrackMatchIndexUnlocked() const
{
    LocalTrackMatchIndex index;
    QSqlQuery query(m_db);
    // Only rows a Jellyfin item can still link to: a real local file and no
    // established Jellyfin identity.
    if (!query.exec("SELECT id, title, album, album_artist, artist, track_number,"
                    " musicbrainz_trackid FROM tracks"
                    " WHERE file_path IS NOT NULL AND jellyfin_id IS NULL")) {
        qWarning() << "Failed to build local track match index:"
                   << query.lastError().text();
        return index;
    }

    while (query.next()) {
        const qint64 id = query.value("id").toLongLong();
        const QString albumKey =
            normalizeMatchKey(query.value("album").toString());
        const QString artistKey = normalizeMatchKey(artistMatchKey(
            query.value("album_artist").toString(), query.value("artist").toString()));
        const QString titleKey = normalizeMatchKey(query.value("title").toString());
        const int trackNumber = query.value("track_number").toInt();

        const QString mbid = query.value("musicbrainz_trackid").toString();
        if (!mbid.isEmpty()) {
            const QString mbKey = normalizeMatchKey(mbid);
            if (!index.byMusicBrainzId.contains(mbKey) || index.byMusicBrainzId.value(mbKey) > id) {
                index.byMusicBrainzId.insert(mbKey, id);
            }
        }

        if (albumKey.isEmpty() || artistKey.isEmpty()) {
            continue;
        }
        const QString positionKey =
            albumKey + QLatin1Char('\x1F') + artistKey + QLatin1Char('\x1F')
            + QString::number(trackNumber);
        if (!index.byPosition.contains(positionKey) || index.byPosition.value(positionKey) > id) {
            index.byPosition.insert(positionKey, id);
        }
        const QString titleKey2 = albumKey + QLatin1Char('\x1F') + artistKey + QLatin1Char('\x1F')
                                  + titleKey;
        if (!index.byTitle.contains(titleKey2) || index.byTitle.value(titleKey2) > id) {
            index.byTitle.insert(titleKey2, id);
        }
    }

    return index;
}

std::optional<qint64> LibraryDatabase::findLocalTrackForJellyfinItemInIndex(
    const LocalTrackMatchIndex &index, const QString &title, const QString &album,
    const QString &albumArtist, const QString &artist, int trackNumber,
    const QString &musicBrainzTrackId) const
{
    // MusicBrainz identity wins over everything else.
    if (!musicBrainzTrackId.isEmpty()) {
        const auto mbHit = index.byMusicBrainzId.constFind(normalizeMatchKey(musicBrainzTrackId));
        if (mbHit != index.byMusicBrainzId.constEnd()) {
            return *mbHit;
        }
    }

    const QString albumKey = normalizeMatchKey(album);
    const QString artistKey =
        normalizeMatchKey(artistMatchKey(albumArtist, artist));
    if (albumKey.isEmpty() || artistKey.isEmpty()) {
        return std::nullopt;
    }

    if (trackNumber > 0) {
        const auto positionHit = index.byPosition.constFind(
            albumKey + QLatin1Char('\x1F') + artistKey + QLatin1Char('\x1F')
            + QString::number(trackNumber));
        if (positionHit != index.byPosition.constEnd()) {
            // The SQL fallback also required a title match — keep that
            // guarantee before accepting the position hit.
            const auto titleHit = index.byTitle.constFind(
                albumKey + QLatin1Char('\x1F') + artistKey + QLatin1Char('\x1F')
                + normalizeMatchKey(title));
            if (titleHit != index.byTitle.constEnd() && *titleHit == *positionHit) {
                return *positionHit;
            }
        }
        return std::nullopt;
    }

    const auto titleHit = index.byTitle.constFind(
        albumKey + QLatin1Char('\x1F') + artistKey + QLatin1Char('\x1F')
        + normalizeMatchKey(title));
    if (titleHit != index.byTitle.constEnd()) {
        return *titleHit;
    }

    return std::nullopt;
}

std::optional<qint64> LibraryDatabase::findLocalTrackForJellyfinItemUnlocked(
    const QString &title, const QString &album, const QString &albumArtist,
    const QString &artist, int trackNumber, const QString &musicBrainzTrackId) const
{
    QSqlQuery query(m_db);

    // MusicBrainz identity wins over everything else.
    if (!musicBrainzTrackId.isEmpty()) {
        query.prepare("SELECT id FROM tracks WHERE file_path IS NOT NULL AND jellyfin_id IS NULL"
                      " AND musicbrainz_trackid = ? ORDER BY id LIMIT 1");
        query.addBindValue(musicBrainzTrackId);
        if (query.exec() && query.next()) {
            return query.value(0).toLongLong();
        }
    }

    // Normalized tag fallback: title + album (case/whitespace-insensitive),
    // track number when the item carries one, album-artist or artist.
    query.prepare("SELECT id FROM tracks"
                  " WHERE file_path IS NOT NULL AND jellyfin_id IS NULL"
                  " AND TRIM(title) = TRIM(?) COLLATE NOCASE"
                  " AND TRIM(album) = TRIM(?) COLLATE NOCASE"
                  " AND (? = 0 OR track_number = ?)"
                  " AND (TRIM(COALESCE(NULLIF(album_artist,''), artist)) = TRIM(?) COLLATE NOCASE"
                  "      OR TRIM(artist) = TRIM(?) COLLATE NOCASE)"
                  " ORDER BY id LIMIT 1");
    query.addBindValue(title);
    query.addBindValue(album);
    query.addBindValue(trackNumber);
    query.addBindValue(trackNumber);
    query.addBindValue(albumArtist);
    query.addBindValue(artist);
    if (query.exec() && query.next()) {
        return query.value(0).toLongLong();
    }

    return std::nullopt;
}

bool LibraryDatabase::linkJellyfinTrack(qint64 trackId, const QString &jellyfinId,
                                        const QString &jellyfinServer)
{
    if (jellyfinId.isEmpty()) {
        return false;
    }

    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("UPDATE tracks SET jellyfin_id = ?, jellyfin_server = ?"
                  " WHERE id = ? AND jellyfin_id IS NULL");
    query.addBindValue(jellyfinId);
    query.addBindValue(jellyfinServer.isEmpty() ? QVariant() : jellyfinServer);
    query.addBindValue(trackId);

    if (!query.exec()) {
        qWarning() << "Failed to link jellyfin track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return false;
    }

    return query.numRowsAffected() > 0;
}

std::optional<qint64> LibraryDatabase::insertStreamingTrack(const Track &track)
{
    if (track.jellyfinId.isEmpty()) {
        return std::nullopt;
    }

    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT id FROM tracks WHERE jellyfin_id = ?");
    query.addBindValue(track.jellyfinId);
    if (!query.exec()) {
        return std::nullopt;
    }
    if (query.next()) {
        return std::nullopt; // already present — callers refresh via updateStreamingTrack
    }

    // Gap-filling rule: a streaming track dropped into an album that exists
    // locally inherits that album's grouping fields, so the album views group
    // it into the same tile instead of emitting a duplicate.
    QString albumArtist = track.albumArtist;
    int year = track.year;
    QString mbAlbumId = track.musicBrainzAlbumId;
    QString mbAlbumArtistId = track.musicBrainzAlbumArtistId;

    QSqlQuery grouping(m_db);
    grouping.prepare("SELECT album_artist, year, musicbrainz_albumid, musicbrainz_albumartistid"
                     " FROM tracks"
                     " WHERE file_path IS NOT NULL"
                     " AND TRIM(album) = TRIM(?) COLLATE NOCASE"
                     " AND (TRIM(COALESCE(NULLIF(album_artist,''), artist)) = TRIM(?) COLLATE NOCASE"
                     "      OR TRIM(artist) = TRIM(?) COLLATE NOCASE)"
                     " LIMIT 1");
    grouping.addBindValue(track.album);
    grouping.addBindValue(track.albumArtist);
    grouping.addBindValue(track.artist);
    if (grouping.exec() && grouping.next()) {
        const QString inheritedArtist = grouping.value("album_artist").toString();
        if (!inheritedArtist.isEmpty()) {
            albumArtist = inheritedArtist;
        }
        const int inheritedYear = grouping.value("year").toInt();
        if (inheritedYear > 0) {
            year = inheritedYear;
        }
        const QString inheritedMbAlbum = grouping.value("musicbrainz_albumid").toString();
        if (!inheritedMbAlbum.isEmpty()) {
            mbAlbumId = inheritedMbAlbum;
        }
        const QString inheritedMbAlbumArtist =
            grouping.value("musicbrainz_albumartistid").toString();
        if (!inheritedMbAlbumArtist.isEmpty()) {
            mbAlbumArtistId = inheritedMbAlbumArtist;
        }
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    query.prepare(R"(
        INSERT INTO tracks (
            file_path, title, artist, album, duration, track_number, disc_number, year,
            album_artist, composer, genre, bpm, lyrics,
            musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
            musicbrainz_albumartistid, musicbrainz_releasegroupid, musicbrainz_workid,
            cover_art_path,
            play_count, last_played, skip_count, rating,
            date_added, date_modified,
            jellyfin_id, jellyfin_server
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    query.addBindValue(QVariant()); // file_path — NULL: this row streams
    query.addBindValue(track.title);
    query.addBindValue(track.artist);
    query.addBindValue(track.album);
    query.addBindValue(track.duration);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.discNumber);
    query.addBindValue(year);
    query.addBindValue(albumArtist);
    query.addBindValue(track.composer);
    query.addBindValue(track.genre);
    query.addBindValue(track.bpm);
    query.addBindValue(track.lyrics);
    query.addBindValue(track.musicBrainzTrackId);
    query.addBindValue(track.musicBrainzArtistId);
    query.addBindValue(mbAlbumId);
    query.addBindValue(mbAlbumArtistId);
    query.addBindValue(track.musicBrainzReleaseGroupId);
    query.addBindValue(track.musicBrainzWorkId);
    query.addBindValue(track.coverArtPath);
    query.addBindValue(track.playCount);
    query.addBindValue(track.lastPlayed);
    query.addBindValue(track.skipCount);
    query.addBindValue(track.rating);
    query.addBindValue(now);
    query.addBindValue(now);
    query.addBindValue(track.jellyfinId);
    query.addBindValue(track.jellyfinServer.isEmpty() ? QVariant() : track.jellyfinServer);

    if (!query.exec()) {
        qWarning() << "Failed to insert streaming track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return std::nullopt;
    }

    return query.lastInsertId().toLongLong();
}

bool LibraryDatabase::updateStreamingTrack(const Track &track)
{
    if (track.jellyfinId.isEmpty()) {
        return false;
    }

    QMutexLocker locker(&m_mutex);

    // Metadata refresh only: file location, cover art and play history are
    // never touched. Empty/zero incoming values keep the stored ones — a
    // refresh from Jellyfin must not degrade data the local rows already have.
    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE tracks SET
            title = COALESCE(NULLIF(?, ''), title),
            artist = COALESCE(NULLIF(?, ''), artist),
            album = COALESCE(NULLIF(?, ''), album),
            duration = CASE WHEN ? > 0 THEN ? ELSE duration END,
            track_number = CASE WHEN ? > 0 THEN ? ELSE track_number END,
            disc_number = CASE WHEN ? > 0 THEN ? ELSE disc_number END,
            year = CASE WHEN ? > 0 THEN ? ELSE year END,
            album_artist = COALESCE(NULLIF(?, ''), album_artist),
            genre = COALESCE(NULLIF(?, ''), genre),
            musicbrainz_trackid = COALESCE(NULLIF(?, ''), musicbrainz_trackid),
            musicbrainz_artistid = COALESCE(NULLIF(?, ''), musicbrainz_artistid),
            musicbrainz_albumid = COALESCE(NULLIF(?, ''), musicbrainz_albumid),
            musicbrainz_albumartistid = COALESCE(NULLIF(?, ''), musicbrainz_albumartistid),
            musicbrainz_releasegroupid = COALESCE(NULLIF(?, ''), musicbrainz_releasegroupid),
            musicbrainz_workid = COALESCE(NULLIF(?, ''), musicbrainz_workid),
            cover_art_path = CASE WHEN file_path IS NULL
                                  THEN COALESCE(NULLIF(?, ''), cover_art_path)
                                  ELSE cover_art_path END
        WHERE jellyfin_id = ?
    )");

    query.addBindValue(track.title);
    query.addBindValue(track.artist);
    query.addBindValue(track.album);
    query.addBindValue(track.duration);
    query.addBindValue(track.duration);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.trackNumber);
    query.addBindValue(track.discNumber);
    query.addBindValue(track.discNumber);
    query.addBindValue(track.year);
    query.addBindValue(track.year);
    query.addBindValue(track.albumArtist);
    query.addBindValue(track.genre);
    query.addBindValue(track.musicBrainzTrackId);
    query.addBindValue(track.musicBrainzArtistId);
    query.addBindValue(track.musicBrainzAlbumId);
    query.addBindValue(track.musicBrainzAlbumArtistId);
    query.addBindValue(track.musicBrainzReleaseGroupId);
    query.addBindValue(track.musicBrainzWorkId);
    // Streaming rows refresh their Jellyfin cover; mapped/local rows keep the
    // local artwork.
    query.addBindValue(track.coverArtPath);
    query.addBindValue(track.jellyfinId);

    if (!query.exec()) {
        qWarning() << "Failed to update streaming track:" << query.lastError().text();
        emit databaseError(query.lastError().text());
        return false;
    }

    return query.numRowsAffected() > 0;
}

int LibraryDatabase::removeStaleStreamingTracks(const QStringList &jellyfinIdsToKeep)
{
    QMutexLocker locker(&m_mutex);

    QStringList placeholders;
    for (int i = 0; i < jellyfinIdsToKeep.size(); ++i) {
        placeholders << "?";
    }

    QSqlQuery query(m_db);
    if (jellyfinIdsToKeep.isEmpty()) {
        // Everything streaming is stale.
        if (!query.exec("DELETE FROM tracks WHERE file_path IS NULL AND jellyfin_id IS NOT NULL")) {
            qWarning() << "Failed to remove stale streaming tracks:"
                       << query.lastError().text();
            return 0;
        }
        return query.numRowsAffected();
    }

    query.prepare(QString("DELETE FROM tracks WHERE file_path IS NULL AND jellyfin_id IS NOT NULL"
                          " AND jellyfin_id NOT IN (%1)")
                      .arg(placeholders.join(",")));
    for (const QString &id : jellyfinIdsToKeep) {
        query.addBindValue(id);
    }

    if (!query.exec()) {
        qWarning() << "Failed to remove stale streaming tracks:" << query.lastError().text();
        return 0;
    }

    return query.numRowsAffected();
}

int LibraryDatabase::reconcileJellyfinTracks()
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    if (!query.exec("SELECT * FROM tracks WHERE file_path IS NULL AND jellyfin_id IS NOT NULL")) {
        return 0;
    }

    QVector<Track> streaming;
    while (query.next()) {
        streaming.append(trackFromQuery(query));
    }
    if (streaming.isEmpty()) {
        return 0;
    }

    // One index build instead of a full-table scan per streaming row.
    const LocalTrackMatchIndex index = buildLocalTrackMatchIndexUnlocked();

    int merged = 0;
    if (!transaction()) {
        return 0;
    }

    QSqlQuery mutate(m_db);
    for (const Track &s : streaming) {
        const auto localId = findLocalTrackForJellyfinItemInIndex(
            index, s.title, s.album, s.albumArtist, s.artist, s.trackNumber,
            s.musicBrainzTrackId);
        if (!localId.has_value()) {
            continue;
        }

        // Free the streaming row's identity FIRST — jellyfin_id is UNIQUE and
        // stamping the local row while the streaming row still holds it would
        // violate the constraint and silently skip the merge.
        mutate.prepare("UPDATE tracks SET jellyfin_id = NULL, jellyfin_server = NULL"
                       " WHERE id = ?");
        mutate.addBindValue(s.id);
        if (!mutate.exec()) {
            rollback();
            return 0;
        }

        // The local row absorbs the streaming row's jellyfin identity.
        mutate.prepare("UPDATE tracks SET jellyfin_id = ?, jellyfin_server = ?"
                       " WHERE id = ? AND jellyfin_id IS NULL");
        mutate.addBindValue(s.jellyfinId);
        mutate.addBindValue(s.jellyfinServer.isEmpty() ? QVariant() : s.jellyfinServer);
        mutate.addBindValue(*localId);
        if (!mutate.exec() || mutate.numRowsAffected() == 0) {
            continue;
        }

        // History and playlist membership follow the surviving local row.
        mutate.prepare("UPDATE playlist_tracks SET track_id = ? WHERE track_id = ?");
        mutate.addBindValue(*localId);
        mutate.addBindValue(s.id);
        mutate.exec();

        mutate.prepare("UPDATE tracks SET play_count = MAX(play_count, ?),"
                       " last_played = MAX(last_played, ?) WHERE id = ?");
        mutate.addBindValue(s.playCount);
        mutate.addBindValue(s.lastPlayed);
        mutate.addBindValue(*localId);
        mutate.exec();

        mutate.prepare("DELETE FROM tracks WHERE id = ?");
        mutate.addBindValue(s.id);
        if (!mutate.exec()) {
            rollback();
            emit databaseError(query.lastError().text());
            return 0;
        }

        ++merged;
    }

    if (!commit()) {
        rollback();
        return 0;
    }

    if (merged > 0) {
        emit libraryChanged();
    }
    return merged;
}

void LibraryDatabase::setJellyfinVisible(bool visible)
{
    {
        QMutexLocker locker(&m_mutex);
        if (m_jellyfinVisible == visible) {
            return;
        }
        m_jellyfinVisible = visible;
    }
    emit jellyfinVisibilityChanged();
}

void LibraryDatabase::notifyLibraryChanged()
{
    emit libraryChanged();
}

QStringList LibraryDatabase::getFilePathsInDirectory(const QString &directory) const
{
    QMutexLocker locker(&m_mutex);

    QStringList paths;
    QSqlQuery query(m_db);
    query.prepare("SELECT file_path FROM tracks WHERE file_path LIKE ?");
    query.addBindValue(directory + "%");

    if (query.exec()) {
        while (query.next()) {
            paths << query.value(0).toString();
        }
    }

    return paths;
}

QVariantList LibraryDatabase::searchTracks(const QString &queryStr, int limit, int offset) const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);

    QString sql = R"(
        SELECT * FROM tracks
        WHERE (title LIKE ? OR artist LIKE ? OR album LIKE ? OR album_artist LIKE ?)
    )";
    if (!jellyfinVisible()) {
        sql += QStringLiteral(" AND file_path IS NOT NULL");
    }
    sql += QStringLiteral(" ORDER BY artist, album, track_number");

    if (limit > 0) {
        sql += " LIMIT ?";
        if (offset > 0) {
            sql += " OFFSET ?";
        }
    }

    query.prepare(sql);
    QString likePattern = "%" + queryStr + "%";
    query.addBindValue(likePattern);
    query.addBindValue(likePattern);
    query.addBindValue(likePattern);
    query.addBindValue(likePattern);

    if (limit > 0) {
        query.addBindValue(limit);
        if (offset > 0) {
            query.addBindValue(offset);
        }
    }

    if (!query.exec()) {
        qWarning() << "Failed to search tracks:" << query.lastError().text();
        return results;
    }

    while (query.next()) {
        results.append(trackToMap(trackFromQuery(query)));
    }

    return results;
}

QVariantList LibraryDatabase::getAllTracks(const QString &filter, int limit, int offset) const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);

    QString sql = "SELECT * FROM tracks";
    if (!filter.isEmpty()) {
        sql += " WHERE " + filter;
        if (!jellyfinVisible()) {
            sql += " AND file_path IS NOT NULL";
        }
    } else if (!jellyfinVisible()) {
        sql += " WHERE file_path IS NOT NULL";
    }
    sql += " ORDER BY artist, album, track_number";

    if (limit > 0) {
        sql += " LIMIT ?";
        if (offset > 0) {
            sql += " OFFSET ?";
        }
    }

    query.prepare(sql);
    if (limit > 0) {
        query.addBindValue(limit);
        if (offset > 0) {
            query.addBindValue(offset);
        }
    }

    if (!query.exec()) {
        qWarning() << "Failed to get all tracks:" << query.lastError().text();
        return results;
    }

    while (query.next()) {
        results.append(trackToMap(trackFromQuery(query)));
    }

    return results;
}

QStringList LibraryDatabase::getAllTrackFilePaths() const
{
    QMutexLocker locker(&m_mutex);

    QStringList paths;
    QSqlQuery query(m_db);
    if (!query.exec("SELECT file_path FROM tracks WHERE file_path IS NOT NULL ORDER BY file_path")) {
        qWarning() << "Failed to get track paths for GIST analysis:" << query.lastError().text();
        return paths;
    }

    while (query.next())
        paths.append(query.value(0).toString());
    return paths;
}

QHash<QString, qint64> LibraryDatabase::getGistAudioFeatureMtimes() const
{
    QMutexLocker locker(&m_mutex);

    QHash<QString, qint64> mtimes;
    QSqlQuery query(m_db);
    if (!query.exec("SELECT file_path, source_mtime FROM track_audio_features WHERE analyzer_version = 1")) {
        qWarning() << "Failed to get GIST feature cache:" << query.lastError().text();
        return mtimes;
    }

    while (query.next())
        mtimes.insert(query.value(0).toString(), query.value(1).toLongLong());
    return mtimes;
}

QVariantList LibraryDatabase::getGistAudioFeatures(const QString &filePath, qint64 sourceMtime) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT features_json FROM track_audio_features "
                  "WHERE file_path = ? AND source_mtime = ? AND analyzer_version = 1");
    query.addBindValue(filePath);
    query.addBindValue(sourceMtime);
    if (!query.exec()) {
        qWarning() << "Failed to get GIST features for" << filePath << query.lastError().text();
        return {};
    }
    if (!query.next())
        return {};

    const QJsonDocument document = QJsonDocument::fromJson(query.value(0).toByteArray());
    if (!document.isArray()) {
        qWarning() << "Invalid stored GIST features for" << filePath;
        return {};
    }
    return document.array().toVariantList();
}

bool LibraryDatabase::saveGistAudioFeatures(const QString &filePath, qint64 sourceMtime,
                                            const QVariantList &features)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("INSERT INTO track_audio_features "
                  "(file_path, source_mtime, analyzer_version, features_json) "
                  "VALUES (?, ?, 1, ?) "
                  "ON CONFLICT(file_path) DO UPDATE SET "
                  "source_mtime = excluded.source_mtime, "
                  "analyzer_version = excluded.analyzer_version, "
                  "features_json = excluded.features_json");
    query.addBindValue(filePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(QJsonDocument(QJsonArray::fromVariantList(features)).toJson(QJsonDocument::Compact));
    if (!query.exec()) {
        qWarning() << "Failed to save GIST features for" << filePath << query.lastError().text();
        return false;
    }
    return true;
}

QVariantList LibraryDatabase::getTracksByArtist(const QString &artist, int limit, int offset) const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);

    QString sql = "SELECT * FROM tracks WHERE artist = ?";
    if (!jellyfinVisible()) {
        sql += " AND file_path IS NOT NULL";
    }
    sql += " ORDER BY year, album, track_number";
    if (limit > 0) {
        sql += " LIMIT ?";
        if (offset > 0) {
            sql += " OFFSET ?";
        }
    }

    query.prepare(sql);
    query.addBindValue(artist);
    if (limit > 0) {
        query.addBindValue(limit);
        if (offset > 0) {
            query.addBindValue(offset);
        }
    }

    if (!query.exec()) {
        qWarning() << "Failed to get tracks by artist:" << query.lastError().text();
        return results;
    }

    while (query.next()) {
        results.append(trackToMap(trackFromQuery(query)));
    }

    return results;
}

QVariantList LibraryDatabase::getTracksByAlbum(const QString &album,
                                               const QString &artist,
                                               int limit,
                                               int offset,
                                               const QString &musicBrainzAlbumId,
                                               int year) const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);

    QString sql;
    if (artist.isEmpty()) {
        sql = "SELECT * FROM tracks WHERE album = ?";
    } else {
        sql = "SELECT * FROM tracks WHERE album = ? AND artist = ?";
    }
    if (!musicBrainzAlbumId.isEmpty())
        sql += " AND musicbrainz_albumid = ?";
    if (year >= 0)
        sql += " AND year = ?";
    if (!jellyfinVisible())
        sql += " AND file_path IS NOT NULL";
    sql += " ORDER BY disc_number, track_number, title COLLATE NOCASE";

    if (limit > 0) {
        sql += " LIMIT ?";
        if (offset > 0) {
            sql += " OFFSET ?";
        }
    }

    query.prepare(sql);
    query.addBindValue(album);
    if (!artist.isEmpty()) {
        query.addBindValue(artist);
    }
    if (!musicBrainzAlbumId.isEmpty())
        query.addBindValue(musicBrainzAlbumId);
    if (year >= 0)
        query.addBindValue(year);
    if (limit > 0) {
        query.addBindValue(limit);
        if (offset > 0) {
            query.addBindValue(offset);
        }
    }

    if (!query.exec()) {
        qWarning() << "Failed to get tracks by album:" << query.lastError().text();
        return results;
    }

    while (query.next()) {
        results.append(trackToMap(trackFromQuery(query)));
    }

    return results;
}

QVariantList LibraryDatabase::getAllArtists() const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM artists ORDER BY artist");

    while (query.next()) {
        Artist artist;
        artist.name = query.value("artist").toString();
        artist.musicBrainzId = query.value("musicbrainz_artistid").toString();
        artist.albumCount = query.value("album_count").toInt();
        artist.trackCount = query.value("track_count").toInt();
        artist.firstYear = query.value("first_year").toInt();
        artist.lastYear = query.value("last_year").toInt();
        results.append(artistToMap(artist));
    }

    return results;
}

std::optional<LibraryDatabase::Artist> LibraryDatabase::getArtist(const QString &name, const QString &musicBrainzId) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    if (musicBrainzId.isEmpty()) {
        query.prepare("SELECT * FROM artists WHERE artist = ?");
        query.addBindValue(name);
    } else {
        query.prepare("SELECT * FROM artists WHERE artist = ? AND musicbrainz_artistid = ?");
        query.addBindValue(name);
        query.addBindValue(musicBrainzId);
    }

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    Artist artist;
    artist.name = query.value("artist").toString();
    artist.musicBrainzId = query.value("musicbrainz_artistid").toString();
    artist.albumCount = query.value("album_count").toInt();
    artist.trackCount = query.value("track_count").toInt();
    artist.firstYear = query.value("first_year").toInt();
    artist.lastYear = query.value("last_year").toInt();

    return artist;
}

QVariantList LibraryDatabase::getAllAlbums() const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM albums ORDER BY artist, year, album");

    while (query.next()) {
        Album album;
        album.name = query.value("album").toString();
        album.artist = query.value("artist").toString();
        album.albumArtist = query.value("album_artist").toString();
        album.musicBrainzId = query.value("musicbrainz_albumid").toString();
        album.musicBrainzAlbumArtistId = query.value("musicbrainz_albumartistid").toString();
        album.year = query.value("year").toInt();
        album.trackCount = query.value("track_count").toInt();
        album.totalDuration = query.value("total_duration").toLongLong();
        album.coverArtPath = query.value("cover_art_path").toString();
        results.append(albumToMap(album));
    }

    return results;
}

QVariantList LibraryDatabase::getAlbumsByArtist(const QString &artist) const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);
    QString sql = "SELECT * FROM albums WHERE artist = ?";
    if (!jellyfinVisible()) {
        sql += " AND NOT jellyfin_only";
    }
    sql += " ORDER BY year, album";
    query.prepare(sql);
    query.addBindValue(artist);

    if (!query.exec()) {
        qWarning() << "Failed to get albums by artist:" << query.lastError().text();
        return results;
    }

    while (query.next()) {
        Album album;
        album.name = query.value("album").toString();
        album.artist = query.value("artist").toString();
        album.albumArtist = query.value("album_artist").toString();
        album.musicBrainzId = query.value("musicbrainz_albumid").toString();
        album.musicBrainzAlbumArtistId = query.value("musicbrainz_albumartistid").toString();
        album.year = query.value("year").toInt();
        album.trackCount = query.value("track_count").toInt();
        album.totalDuration = query.value("total_duration").toLongLong();
        album.coverArtPath = query.value("cover_art_path").toString();
        results.append(albumToMap(album));
    }

    return results;
}

std::optional<LibraryDatabase::Album> LibraryDatabase::getAlbum(const QString &name, const QString &artist, const QString &albumArtist) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    if (albumArtist.isEmpty()) {
        query.prepare("SELECT * FROM albums WHERE album = ? AND artist = ?");
        query.addBindValue(name);
        query.addBindValue(artist);
    } else {
        query.prepare("SELECT * FROM albums WHERE album = ? AND artist = ? AND album_artist = ?");
        query.addBindValue(name);
        query.addBindValue(artist);
        query.addBindValue(albumArtist);
    }

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    Album album;
    album.name = query.value("album").toString();
    album.artist = query.value("artist").toString();
    album.albumArtist = query.value("album_artist").toString();
    album.musicBrainzId = query.value("musicbrainz_albumid").toString();
    album.musicBrainzAlbumArtistId = query.value("musicbrainz_albumartistid").toString();
    album.year = query.value("year").toInt();
    album.trackCount = query.value("track_count").toInt();
    album.totalDuration = query.value("total_duration").toLongLong();
    album.coverArtPath = query.value("cover_art_path").toString();

    return album;
}

QVariantList LibraryDatabase::getAllGenres() const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);
    if (jellyfinVisible()) {
        query.exec("SELECT * FROM genres ORDER BY genre");
    } else {
        query.exec("SELECT * FROM genres WHERE NOT jellyfin_only ORDER BY genre");
    }

    while (query.next()) {
        QVariantMap map;
        map["name"] = query.value("genre").toString();
        map["trackCount"] = query.value("track_count").toInt();
        results.append(map);
    }

    return results;
}

LibraryDatabase::LibraryStats LibraryDatabase::getLibraryStats() const
{
    QMutexLocker locker(&m_mutex);

    LibraryStats stats;
    QSqlQuery query(m_db);

    query.exec("SELECT COUNT(*) FROM tracks");
    if (query.next()) stats.trackCount = query.value(0).toInt();

    query.exec("SELECT COUNT(DISTINCT artist) FROM tracks WHERE artist != ''");
    if (query.next()) stats.artistCount = query.value(0).toInt();

    query.exec("SELECT COUNT(DISTINCT album) FROM tracks WHERE album != ''");
    if (query.next()) stats.albumCount = query.value(0).toInt();

    query.exec("SELECT SUM(duration) FROM tracks");
    if (query.next()) stats.totalDuration = query.value(0).toLongLong();

    query.exec("SELECT SUM(file_size) FROM tracks");
    if (query.next()) stats.totalSize = query.value(0).toLongLong();

    return stats;
}

void LibraryDatabase::saveScanState(const ScanState &state)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO scan_state (directory, last_scanned, last_mtime, file_count, status)
        VALUES (?, ?, ?, ?, ?)
    )");
    query.addBindValue(state.directory);
    query.addBindValue(state.lastScanned);
    query.addBindValue(state.lastMtime);
    query.addBindValue(state.fileCount);
    query.addBindValue(state.status);

    if (!query.exec()) {
        qWarning() << "Failed to save scan state:" << query.lastError().text();
    }
}

std::optional<LibraryDatabase::ScanState> LibraryDatabase::getScanState(const QString &directory) const
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM scan_state WHERE directory = ?");
    query.addBindValue(directory);

    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    ScanState state;
    state.directory = query.value("directory").toString();
    state.lastScanned = query.value("last_scanned").toLongLong();
    state.lastMtime = query.value("last_mtime").toLongLong();
    state.fileCount = query.value("file_count").toInt();
    state.status = query.value("status").toString();

    return state;
}

QVariantList LibraryDatabase::getAllScanStates() const
{
    QMutexLocker locker(&m_mutex);

    QVariantList results;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM scan_state ORDER BY directory");

    while (query.next()) {
        QVariantMap map;
        map["directory"] = query.value("directory").toString();
        map["lastScanned"] = query.value("last_scanned").toLongLong();
        map["lastMtime"] = query.value("last_mtime").toLongLong();
        map["fileCount"] = query.value("file_count").toInt();
        map["status"] = query.value("status").toString();
        results.append(map);
    }

    return results;
}

void LibraryDatabase::incrementPlayCount(qint64 trackId)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("UPDATE tracks SET play_count = play_count + 1 WHERE id = ?");
    query.addBindValue(trackId);
    query.exec();
}

void LibraryDatabase::updateLastPlayed(qint64 trackId, qint64 timestamp)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("UPDATE tracks SET last_played = ? WHERE id = ?");
    query.addBindValue(timestamp);
    query.addBindValue(trackId);
    query.exec();
}

void LibraryDatabase::incrementSkipCount(qint64 trackId)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("UPDATE tracks SET skip_count = skip_count + 1 WHERE id = ?");
    query.addBindValue(trackId);
    query.exec();
}

void LibraryDatabase::setRating(qint64 trackId, int rating)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare("UPDATE tracks SET rating = ? WHERE id = ?");
    query.addBindValue(rating);
    query.addBindValue(trackId);
    query.exec();
}

bool LibraryDatabase::transaction()
{
    // BEGIN IMMEDIATE acquires the write lock up front. A plain BEGIN
    // (deferred) starts a WAL read snapshot at the first statement; when the
    // scanner's background connection commits during that snapshot, the
    // page's later writes hit a read-upgrade deadlock — SQLITE_BUSY returned
    // IMMEDIATELY, bypassing the busy timeout. That is what dropped tracks
    // during the startup sync.
    QSqlQuery query(m_db);
    if (!query.exec("BEGIN IMMEDIATE;")) {
        qWarning() << "Failed to begin transaction:" << query.lastError().text();
        return false;
    }
    return true;
}

bool LibraryDatabase::commit()
{
    return m_db.commit();
}

bool LibraryDatabase::rollback()
{
    return m_db.rollback();
}

bool LibraryDatabase::vacuum()
{
    QMutexLocker locker(&m_mutex);
    QSqlQuery query(m_db);
    return query.exec("VACUUM;");
}

QString LibraryDatabase::lastError() const
{
    return m_db.lastError().text();
}