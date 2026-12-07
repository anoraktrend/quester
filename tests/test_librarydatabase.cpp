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
        // The v2 schema shipped with views over tracks — they must survive
        // (or at least not break) the v3 table rebuild.
        QVERIFY(q.exec(QStringLiteral(
            "CREATE VIEW IF NOT EXISTS artists AS"
            " SELECT artist, musicbrainz_artistid, COUNT(DISTINCT album) as album_count,"
            " COUNT(*) as track_count, MIN(year) as first_year, MAX(year) as last_year"
            " FROM tracks WHERE artist != '' GROUP BY artist, musicbrainz_artistid;")));
        QVERIFY(q.exec(QStringLiteral(
            "CREATE VIEW IF NOT EXISTS albums AS"
            " SELECT album, artist, album_artist, musicbrainz_albumid, musicbrainz_albumartistid,"
            " year, COUNT(*) as track_count, SUM(duration) as total_duration,"
            " MAX(cover_art_path) as cover_art_path, MIN(file_path) as file_path, MIN(id) as track_id"
            " FROM tracks WHERE album != '' GROUP BY album, artist, album_artist, musicbrainz_albumid, year;")));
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
    void initializeSetsBusyTimeout()
    {
        // Two connections write this database concurrently (library sync on
        // the main connection, the scanner's background connection) — without
        // a busy timeout a lock collision fails instantly and the sync
        // silently drops tracks.
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/busy.db")));
        QSqlQuery q(db.m_db);
        QVERIFY(q.exec(QStringLiteral("PRAGMA busy_timeout")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 5000);
    }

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

    void linksLocalTrackByMusicBrainzId()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/linkmb.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/hannya.flac");
        local.title = QStringLiteral("HANNYA");
        local.album = QStringLiteral("浮遊空間");
        local.artist = QStringLiteral("亜蘭知子");
        local.albumArtist = QStringLiteral("亜蘭知子");
        local.musicBrainzTrackId = QStringLiteral("mb1");
        QVERIFY(db.upsertTrack(local).has_value());

        // MusicBrainz id wins even when every other field differs.
        const auto found = db.findLocalTrackForJellyfinItem(
            QStringLiteral("Totally Different Title"), QStringLiteral("Other Album"),
            QStringLiteral("Other Artist"), QStringLiteral("Other Artist"), 0,
            QStringLiteral("mb1"));
        QVERIFY(found.has_value());

        QVERIFY(db.linkJellyfinTrack(*found, QStringLiteral("jf-l1"), QStringLiteral("https://s")));
        const auto mapped = db.getTrackByJellyfinId(QStringLiteral("jf-l1"));
        QVERIFY(mapped.has_value());
        QCOMPARE(mapped->filePath, local.filePath);
        QCOMPARE(mapped->jellyfinServer, QStringLiteral("https://s"));
    }

    void linksLocalTrackByNormalizedFallback()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/linkfb.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/natsu.flac");
        local.title = QStringLiteral("HANNYA");
        local.album = QStringLiteral("浮遊空間");
        local.artist = QStringLiteral("亜蘭知子");
        local.albumArtist = QStringLiteral("亜蘭知子");
        local.trackNumber = 7;
        local.year = 1984;
        QVERIFY(db.upsertTrack(local).has_value());

        // Different case + stray whitespace, no MusicBrainz id on either side.
        const auto found = db.findLocalTrackForJellyfinItem(
            QStringLiteral(" hannya "), QStringLiteral(" 浮遊空間 "),
            QStringLiteral("亜蘭知子"), QStringLiteral("亜蘭知子"), 7, QString());
        QVERIFY(found.has_value());
        QCOMPARE(*found, db.getTrackByPath(local.filePath)->id);
    }

    void insertsStreamingRowWithNullPathAndRejectsDuplicateJellyfinId()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/streamins.db")));

        LibraryDatabase::Track t;
        t.title = QStringLiteral("Streamed Song");
        t.artist = QStringLiteral("Artist S");
        t.album = QStringLiteral("Album S");
        t.albumArtist = QStringLiteral("Artist S");
        t.jellyfinId = QStringLiteral("jf-s1");
        t.jellyfinServer = QStringLiteral("https://s");
        const auto id = db.insertStreamingTrack(t);
        QVERIFY(id.has_value());

        const auto back = db.getTrackByJellyfinId(QStringLiteral("jf-s1"));
        QVERIFY(back.has_value());
        QVERIFY(back->filePath.isEmpty());
        QCOMPARE(back->id, *id);

        LibraryDatabase::Track dup = t;
        dup.title = QStringLiteral("Other Song");
        QVERIFY(!db.insertStreamingTrack(dup).has_value());
    }

    void insertsStreamingRowInheritingAlbumGrouping()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/inherit.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/yuuutsu.flac");
        local.title = QStringLiteral("Dilemma: Nijugo Sai No Yuutsu");
        local.artist = QStringLiteral("亜蘭知子");
        local.album = QStringLiteral("浮遊空間");
        local.albumArtist = QStringLiteral("亜蘭知子");
        local.year = 1984;
        local.musicBrainzAlbumId = QStringLiteral("mba1");
        local.musicBrainzAlbumArtistId = QStringLiteral("mbaa1");
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Hito Natsu No Tapestry");
        stream.artist = QStringLiteral("亜蘭知子");
        stream.album = QStringLiteral(" 浮遊空間 ");   // stray whitespace, like the server sends
        stream.albumArtist = QStringLiteral("亜蘭知子");
        stream.jellyfinId = QStringLiteral("jf-i1");
        stream.jellyfinServer = QStringLiteral("https://s");
        const auto id = db.insertStreamingTrack(stream);
        QVERIFY(id.has_value());

        const auto back = db.getTrackByJellyfinId(QStringLiteral("jf-i1"));
        QVERIFY(back.has_value());
        QCOMPARE(back->year, 1984);
        QCOMPARE(back->musicBrainzAlbumId, QStringLiteral("mba1"));
        QCOMPARE(back->musicBrainzAlbumArtistId, QStringLiteral("mbaa1"));
        QCOMPARE(back->albumArtist, QStringLiteral("亜蘭知子"));
    }

    void updateStreamingTrackPreservesFileAndHistory()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/updstr.db")));

        LibraryDatabase::Track mapped;
        mapped.filePath = m_dir.path() + QStringLiteral("/downloaded.flac");
        mapped.title = QStringLiteral("Midnight Pretenders");
        mapped.artist = QStringLiteral("亜蘭知子");
        mapped.album = QStringLiteral("浮遊空間");
        mapped.coverArtPath = QStringLiteral("file:///local/art.png");
        mapped.jellyfinId = QStringLiteral("jf-m1");
        mapped.jellyfinServer = QStringLiteral("https://s");
        mapped.playCount = 5;
        mapped.lastPlayed = 1000;
        QVERIFY(db.upsertTrack(mapped).has_value());

        LibraryDatabase::Track updated;
        updated.title = QStringLiteral("Midnight Pretenders (Remastered)");
        updated.artist = QStringLiteral("亜蘭知子");
        updated.album = QStringLiteral("浮遊空間");
        updated.duration = 344000;
        updated.coverArtPath = QStringLiteral("file:///jellyfin/cover.png"); // must NOT apply
        updated.jellyfinId = QStringLiteral("jf-m1");
        updated.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.updateStreamingTrack(updated));

        const auto back = db.getTrackByJellyfinId(QStringLiteral("jf-m1"));
        QVERIFY(back.has_value());
        QCOMPARE(back->filePath, mapped.filePath);      // file location survives
        QCOMPARE(back->playCount, 5);                    // history survives
        QCOMPARE(back->lastPlayed, qint64(1000));
        QCOMPARE(back->title, QStringLiteral("Midnight Pretenders (Remastered)"));
        QCOMPARE(back->duration, qint64(344000));
        QCOMPARE(back->coverArtPath, QStringLiteral("file:///local/art.png")); // local art survives

        // A STREAMING row's cover is refreshed (it has no local artwork).
        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed Song");
        stream.artist = QStringLiteral("A");
        stream.album = QStringLiteral("AL");
        stream.jellyfinId = QStringLiteral("jf-s9");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(stream).has_value());

        LibraryDatabase::Track streamUpdate;
        streamUpdate.title = QStringLiteral("Streamed Song");
        streamUpdate.artist = QStringLiteral("A");
        streamUpdate.album = QStringLiteral("AL");
        streamUpdate.coverArtPath = QStringLiteral("file:///jellyfin/cached.png");
        streamUpdate.jellyfinId = QStringLiteral("jf-s9");
        streamUpdate.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.updateStreamingTrack(streamUpdate));

        QCOMPARE(db.getTrackByJellyfinId(QStringLiteral("jf-s9"))->coverArtPath,
                 QStringLiteral("file:///jellyfin/cached.png"));
    }

    void removeStaleStreamingTracksSparesLocalAndMapped()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/stale.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/plain.flac");
        local.title = QStringLiteral("Plain Local");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track mapped;
        mapped.filePath = m_dir.path() + QStringLiteral("/mapped.flac");
        mapped.title = QStringLiteral("Mapped");
        mapped.artist = QStringLiteral("A");
        mapped.album = QStringLiteral("AL");
        mapped.jellyfinId = QStringLiteral("jf-keep1");
        mapped.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.upsertTrack(mapped).has_value());

        LibraryDatabase::Track keep;
        keep.title = QStringLiteral("Keep Streaming");
        keep.artist = QStringLiteral("A");
        keep.album = QStringLiteral("AL");
        keep.jellyfinId = QStringLiteral("jf-keep2");
        keep.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(keep).has_value());

        LibraryDatabase::Track gone;
        gone.title = QStringLiteral("Gone Streaming");
        gone.artist = QStringLiteral("A");
        gone.album = QStringLiteral("AL");
        gone.jellyfinId = QStringLiteral("jf-gone");
        gone.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(gone).has_value());

        QCOMPARE(db.removeStaleStreamingTracks(
                     {QStringLiteral("jf-keep1"), QStringLiteral("jf-keep2")}),
                 1);
        QVERIFY(db.getTrackByPath(local.filePath).has_value());
        QVERIFY(db.getTrackByJellyfinId(QStringLiteral("jf-keep1")).has_value());
        QVERIFY(db.getTrackByJellyfinId(QStringLiteral("jf-keep2")).has_value());
        QVERIFY(!db.getTrackByJellyfinId(QStringLiteral("jf-gone")).has_value());
    }

    void reconcileFoldsStreamingRowIntoLaterLocalRow()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/reconcile.db")));

        // The track was streamed first (history accrued), then the file
        // appeared in a scanned folder.
        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Song S");
        stream.artist = QStringLiteral("Artist S");
        stream.album = QStringLiteral("Album S");
        stream.albumArtist = QStringLiteral("Artist S");
        stream.jellyfinId = QStringLiteral("jf-r1");
        stream.jellyfinServer = QStringLiteral("https://s");
        stream.playCount = 3;
        stream.lastPlayed = 500;
        const auto streamId = db.insertStreamingTrack(stream);
        QVERIFY(streamId.has_value());

        {
            QSqlQuery q(db.m_db);
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO playlists (name, created, modified) VALUES ('P', 0, 0)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO playlist_tracks (playlist_id, track_id, position) VALUES (1, %1, 0)")
                                 .arg(*streamId)));
        }

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/songs.flac");
        local.title = QStringLiteral("Song S");
        local.artist = QStringLiteral("Artist S");
        local.album = QStringLiteral("Album S");
        local.albumArtist = QStringLiteral("Artist S");
        local.playCount = 1;
        const auto localId = db.upsertTrack(local);
        QVERIFY(localId.has_value());

        QCOMPARE(db.reconcileJellyfinTracks(), 1);

        const auto merged = db.getTrackByJellyfinId(QStringLiteral("jf-r1"));
        QVERIFY(merged.has_value());
        QCOMPARE(merged->id, *localId);
        QCOMPARE(merged->filePath, local.filePath);
        QCOMPARE(merged->playCount, 3);                  // MAX(local, streaming)
        QCOMPARE(merged->lastPlayed, qint64(500));
        QCOMPARE(scalar(db, QStringLiteral(
                                 "SELECT track_id FROM playlist_tracks WHERE playlist_id = 1")),
                 *localId);
        QCOMPARE(scalar(db, QStringLiteral("SELECT COUNT(*) FROM tracks WHERE title = 'Song S'")), 1);
        QCOMPARE(db.reconcileJellyfinTracks(), 0);       // converged
    }

    void visibilityFlagFiltersTrackQueries()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/visfilt.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/v.flac");
        local.title = QStringLiteral("Local Visible");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed Hidden");
        stream.artist = QStringLiteral("A");
        stream.album = QStringLiteral("AL");
        stream.jellyfinId = QStringLiteral("jf-v1");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(stream).has_value());

        QCOMPARE(db.getAllTracks().size(), 2);
        // Both rows share artist "A" — the search term matches either.
        QCOMPARE(db.searchTracks(QStringLiteral("A")).size(), 2);

        db.setJellyfinVisible(false);
        QCOMPARE(db.getAllTracks().size(), 1);
        QCOMPARE(db.searchTracks(QStringLiteral("A")).size(), 1);
        QCOMPARE(db.getAllTracks().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Local Visible"));

        db.setJellyfinVisible(true);
        QCOMPARE(db.getAllTracks().size(), 2);
    }

    void scannerSweepDemotesMappedRowsWhoseFileVanished()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/sweep-demotion.db")));

        LibraryDatabase::Track mapped;
        mapped.filePath = m_dir.path() + QStringLiteral("/vanished.flac");
        mapped.title = QStringLiteral("Vanished Mapped Song");
        mapped.artist = QStringLiteral("A");
        mapped.album = QStringLiteral("AL");
        mapped.jellyfinId = QStringLiteral("jf-d1");
        mapped.jellyfinServer = QStringLiteral("https://s");
        mapped.playCount = 4;
        QVERIFY(db.upsertTrack(mapped).has_value());

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/present.flac");
        local.title = QStringLiteral("Present Local Song");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());

        // Sweep keeps only /present.flac — the mapped row's file is gone.
        QCOMPARE(db.removeTracksNotInPaths({local.filePath}), 0);

        const auto demoted = db.getTrackByJellyfinId(QStringLiteral("jf-d1"));
        QVERIFY(demoted.has_value());
        QVERIFY(demoted->filePath.isEmpty());            // demoted, not deleted
        QCOMPARE(demoted->playCount, 4);                 // history survived
        QVERIFY(db.getTrackByPath(local.filePath).has_value());
    }

    void scannerSweepStillDeletesPureLocalRows()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/sweep-delete.db")));

        LibraryDatabase::Track present;
        present.filePath = m_dir.path() + QStringLiteral("/present.flac");
        present.title = QStringLiteral("Present");
        present.artist = QStringLiteral("A");
        present.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(present).has_value());

        LibraryDatabase::Track absent;
        absent.filePath = m_dir.path() + QStringLiteral("/absent.flac");
        absent.title = QStringLiteral("Absent");
        absent.artist = QStringLiteral("A");
        absent.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(absent).has_value());

        QCOMPARE(db.removeTracksNotInPaths({present.filePath}), 1);
        QVERIFY(!db.getTrackByPath(absent.filePath).has_value());
        QVERIFY(db.getTrackByPath(present.filePath).has_value());
    }

    void removeTrackDemotesMappedRowInsteadOfDeleting()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/rmdemote.db")));

        LibraryDatabase::Track mapped;
        mapped.filePath = m_dir.path() + QStringLiteral("/gone.flac");
        mapped.title = QStringLiteral("Vanished");
        mapped.artist = QStringLiteral("A");
        mapped.album = QStringLiteral("AL");
        mapped.jellyfinId = QStringLiteral("jf-r1");
        mapped.jellyfinServer = QStringLiteral("https://s");
        mapped.playCount = 4;
        QVERIFY(db.upsertTrack(mapped).has_value());

        // The file-watcher delete path lands here: the local file is gone but
        // the Jellyfin identity keeps the track (and its history) alive.
        QVERIFY(db.removeTrack(mapped.filePath));

        const auto demoted = db.getTrackByJellyfinId(QStringLiteral("jf-r1"));
        QVERIFY(demoted.has_value());
        QVERIFY(demoted->filePath.isEmpty());
        QCOMPARE(demoted->playCount, 4);

        // A pure-local row is deleted as before.
        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/plain.flac");
        local.title = QStringLiteral("Plain");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());
        QVERIFY(db.removeTrack(local.filePath));
        QVERIFY(!db.getTrackByPath(local.filePath).has_value());
    }

    void trackToMapExposesPlaybackUrlAndJellyfinId()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/playurl.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/local.flac");
        local.title = QStringLiteral("Local");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        const auto localId = db.upsertTrack(local);
        QVERIFY(localId.has_value());

        const auto localBack = db.getTrack(*localId);
        QVERIFY(localBack.has_value());
        const QVariantMap localMap = db.trackToMap(*localBack);
        QCOMPARE(localMap.value(QStringLiteral("playbackUrl")).toString(),
                 QUrl::fromLocalFile(local.filePath).toString());
        QVERIFY(localMap.value(QStringLiteral("jellyfinId")).toString().isEmpty());

        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed");
        stream.artist = QStringLiteral("A");
        stream.album = QStringLiteral("AL");
        stream.jellyfinId = QStringLiteral("jf-p1");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(stream).has_value());

        const auto streamBack = db.getTrackByJellyfinId(QStringLiteral("jf-p1"));
        QVERIFY(streamBack.has_value());
        const QVariantMap streamMap = db.trackToMap(*streamBack);
        QCOMPARE(streamMap.value(QStringLiteral("playbackUrl")).toString(),
                 QStringLiteral("jellyfin://jf-p1"));
        QCOMPARE(streamMap.value(QStringLiteral("jellyfinId")).toString(),
                 QStringLiteral("jf-p1"));
    }
};

QTEST_GUILESS_MAIN(TestLibraryDatabase)

#include "test_librarydatabase.moc"
