#include <QtTest>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariantMap>

#include "library/librarydatabase.h"

class TestLibraryDatabase : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    // Builds a pre-v3 (schema version 2) database file: the old tracks table
    // (file_path UNIQUE NOT NULL, no jellyfin columns) plus playlists and
    // playlist_tracks, two tracks, one playlist with one entry, user_version=2.
    static void createV2Database(const QString &path)
    {
        QSqlDatabase raw = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                     QStringLiteral("v2_setup"));
        raw.setDatabaseName(path);
        QVERIFY(raw.open());
        QSqlQuery q(raw);
        QVERIFY(q.exec(QStringLiteral(
            "CREATE TABLE tracks ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " file_path TEXT UNIQUE NOT NULL,"
            " file_hash BLOB, file_size INTEGER DEFAULT 0, file_mtime INTEGER DEFAULT 0,"
            " title TEXT NOT NULL DEFAULT '', artist TEXT NOT NULL DEFAULT '',"
            " album TEXT NOT NULL DEFAULT '', duration INTEGER NOT NULL DEFAULT 0,"
            " track_number INTEGER DEFAULT 0, disc_number INTEGER DEFAULT 0, year INTEGER DEFAULT 0,"
            " album_artist TEXT DEFAULT '', composer TEXT DEFAULT '', genre TEXT DEFAULT '',"
            " bpm INTEGER DEFAULT 0, lyrics TEXT DEFAULT '',"
            " replaygain_track_gain REAL, replaygain_track_peak REAL,"
            " replaygain_album_gain REAL, replaygain_album_peak REAL,"
            " musicbrainz_trackid TEXT, musicbrainz_artistid TEXT, musicbrainz_albumid TEXT,"
            " musicbrainz_albumartistid TEXT, musicbrainz_releasegroupid TEXT, musicbrainz_workid TEXT,"
            " acoustid_fingerprint TEXT, acoustid_id TEXT,"
            " cover_art_path TEXT, cover_art_mime TEXT, cover_art_width INTEGER DEFAULT 0,"
            " cover_art_height INTEGER DEFAULT 0, has_embedded_art BOOLEAN DEFAULT 0,"
            " play_count INTEGER DEFAULT 0, last_played INTEGER DEFAULT 0,"
            " skip_count INTEGER DEFAULT 0, rating INTEGER DEFAULT 0,"
            " date_added INTEGER NOT NULL, date_modified INTEGER NOT NULL)")));
        QVERIFY(q.exec(QStringLiteral(
            "CREATE TABLE playlists ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT UNIQUE NOT NULL,"
            " description TEXT DEFAULT '', created INTEGER NOT NULL, modified INTEGER NOT NULL)")));
        QVERIFY(q.exec(QStringLiteral(
            "CREATE TABLE playlist_tracks ("
            " playlist_id INTEGER NOT NULL, track_id INTEGER NOT NULL, position INTEGER NOT NULL,"
            " PRIMARY KEY (playlist_id, track_id),"
            " FOREIGN KEY (playlist_id) REFERENCES playlists(id) ON DELETE CASCADE,"
            " FOREIGN KEY (track_id) REFERENCES tracks(id) ON DELETE CASCADE)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (file_path, title, artist, album, year, musicbrainz_trackid,"
            " play_count, date_added, date_modified) VALUES"
            " ('/music/a.flac', 'Song A', 'Artist One', 'Album One', 1984, 'mb-a', 3, 100, 100),"
            " ('/music/b.flac', 'Song B', 'Artist Two', 'Album Two', 1991, 'mb-b', 0, 100, 100)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO playlists (name, created, modified) VALUES ('Faves', 100, 100)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO playlist_tracks (playlist_id, track_id, position) VALUES (1, 1, 0)")));
        QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = 2")));
        raw.close();
        QSqlDatabase::removeDatabase(QStringLiteral("v2_setup"));
    }

    static int scalar(LibraryDatabase &db, const QString &sql)
    {
        QSqlQuery q(db.m_db);
        if (!q.exec(sql) || !q.next()) {
            qWarning() << "scalar() failed:" << q.lastError().text() << "for" << sql;
            return -1;
        }
        return q.value(0).toInt();
    }

private slots:
    void freshDatabaseIsV3()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/fresh.db")));
        QCOMPARE(db.schemaVersion(), 3);
        QSqlQuery q(db.m_db);
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (title, jellyfin_id, jellyfin_server, date_added, date_modified)"
            " VALUES ('T', 'jf1', 'https://s', 0, 0)")));
    }

    void multipleNullPathRowsAllowed()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/nullpaths.db")));
        QSqlQuery q(db.m_db);
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (title, jellyfin_id, date_added, date_modified)"
            " VALUES ('T1', 'jf1', 0, 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (title, jellyfin_id, date_added, date_modified)"
            " VALUES ('T2', 'jf2', 0, 0)")));
        QCOMPARE(scalar(db, QStringLiteral("SELECT COUNT(*) FROM tracks")), 2);
    }

    void duplicateJellyfinIdRejected()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/dupjid.db")));
        QSqlQuery q(db.m_db);
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (title, jellyfin_id, date_added, date_modified)"
            " VALUES ('T1', 'jf1', 0, 0)")));
        QVERIFY(!q.exec(QStringLiteral(
            "INSERT INTO tracks (title, jellyfin_id, date_added, date_modified)"
            " VALUES ('T2', 'jf1', 0, 0)")));
    }

    void migratesV2DatabasePreservingRowsAndPlaylists()
    {
        const QString path = m_dir.path() + QStringLiteral("/legacy.db");
        createV2Database(path);
        LibraryDatabase db;
        QVERIFY(db.initialize(path));
        QCOMPARE(db.schemaVersion(), 3);
        QCOMPARE(scalar(db, QStringLiteral("SELECT COUNT(*) FROM tracks")), 2);
        QCOMPARE(scalar(db, QStringLiteral("SELECT COUNT(*) FROM playlist_tracks")), 1);

        const auto track = db.getTrackByPath(QStringLiteral("/music/a.flac"));
        QVERIFY(track.has_value());
        QCOMPARE(track->title, QStringLiteral("Song A"));
        QCOMPARE(track->artist, QStringLiteral("Artist One"));
        QCOMPARE(track->year, 1984);
        QCOMPARE(track->musicBrainzTrackId, QStringLiteral("mb-a"));
        QCOMPARE(track->playCount, 3);
    }

    void trackRoundTripsJellyfinFields()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/roundtrip.db")));
        LibraryDatabase::Track t;
        t.filePath = m_dir.path() + QStringLiteral("/x.flac");
        t.title = QStringLiteral("X");
        t.artist = QStringLiteral("AR");
        t.album = QStringLiteral("AL");
        t.jellyfinId = QStringLiteral("jf9");
        t.jellyfinServer = QStringLiteral("https://s");
        const auto id = db.upsertTrack(t);
        QVERIFY(id.has_value());

        const auto back = db.getTrackByPath(t.filePath);
        QVERIFY(back.has_value());
        QCOMPARE(back->jellyfinId, QStringLiteral("jf9"));
        QCOMPARE(back->jellyfinServer, QStringLiteral("https://s"));
        QCOMPARE(back->id, *id);

        const QVariantMap map = db.trackToMap(*back);
        QVERIFY(map.contains(QStringLiteral("jellyfinId")));
        QCOMPARE(map.value(QStringLiteral("jellyfinId")).toString(), QStringLiteral("jf9"));
    }

    void viewsExposeJellyfinOnly()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/views.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/local.flac");
        local.title = QStringLiteral("Local Song");
        local.artist = QStringLiteral("Artist One");
        local.album = QStringLiteral("Album One");
        local.albumArtist = QStringLiteral("Artist One");
        local.year = 1984;
        QVERIFY(db.upsertTrack(local).has_value());

        QSqlQuery q(db.m_db);
        // The streaming row in Album One carries the album's grouping fields
        // (year 1984) — that is what Task 2's inheritance rule produces.
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO tracks (title, artist, album, album_artist, year, jellyfin_id,"
            " date_added, date_modified) VALUES"
            " ('Streamed In Album One', 'Artist One', 'Album One', 'Artist One', 1984, 'jf1', 0, 0),"
            " ('Streamed Only Song', 'Artist Two', 'Album Two', 'Artist Two', 0, 'jf2', 0, 0)")));

        QCOMPARE(scalar(db, QStringLiteral(
                                 "SELECT jellyfin_only FROM albums WHERE album = 'Album One'")),
                 0);
        QCOMPARE(scalar(db, QStringLiteral(
                                 "SELECT jellyfin_only FROM albums WHERE album = 'Album Two'")),
                 1);
        QCOMPARE(scalar(db, QStringLiteral(
                                 "SELECT jellyfin_only FROM artists WHERE artist = 'Artist Two'")),
                 1);
    }
};

QTEST_GUILESS_MAIN(TestLibraryDatabase)

#include "test_librarydatabase.moc"
