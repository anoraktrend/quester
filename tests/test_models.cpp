#include <QtTest>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>

#include "library/librarydatabase.h"
#include "models/qalbummodel.h"
#include "models/qartistmodel.h"
#include "models/qtrackmodel.h"

// Disconnect semantics: streaming rows (and jellyfin-only albums/artists)
// vanish from the models while no Jellyfin session is active.
class TestModels : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    void spinUntilModelSettled()
    {
        // Model refreshes arrive via queued connections.
        QTest::qWait(50);
    }

private slots:
    void init()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void trackModelHidesStreamingRowsWhenDisconnected()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/tracks.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/local.flac");
        local.title = QStringLiteral("Local Song");
        local.artist = QStringLiteral("A");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed Song");
        stream.artist = QStringLiteral("A");
        stream.album = QStringLiteral("AL");
        stream.jellyfinId = QStringLiteral("jf-t1");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(stream).has_value());

        QTrackModel model(&db);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);

        db.setJellyfinVisible(false);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 1);

        db.setJellyfinVisible(true);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);
    }

    void albumModelHidesJellyfinOnlyAlbums()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/albums.db")));

        // Mixed album: one local + one streaming track — always visible.
        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/m1.flac");
        local.title = QStringLiteral("Mixed Local");
        local.artist = QStringLiteral("Artist M");
        local.album = QStringLiteral("Mixed Album");
        local.albumArtist = QStringLiteral("Artist M");
        local.year = 1984;
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track streamMixed;
        streamMixed.title = QStringLiteral("Mixed Streamed");
        streamMixed.artist = QStringLiteral("Artist M");
        streamMixed.album = QStringLiteral("Mixed Album");
        streamMixed.albumArtist = QStringLiteral("Artist M");
        streamMixed.year = 1984;
        streamMixed.jellyfinId = QStringLiteral("jf-m1");
        streamMixed.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(streamMixed).has_value());

        // Jellyfin-only album: invisible while disconnected.
        LibraryDatabase::Track streamOnly;
        streamOnly.title = QStringLiteral("Only Streamed");
        streamOnly.artist = QStringLiteral("Artist J");
        streamOnly.album = QStringLiteral("Jellyfin Album");
        streamOnly.albumArtist = QStringLiteral("Artist J");
        streamOnly.year = 1990;
        streamOnly.jellyfinId = QStringLiteral("jf-j1");
        streamOnly.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(streamOnly).has_value());

        QAlbumModel model(&db);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);

        db.setJellyfinVisible(false);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 1); // the mixed album stays

        db.setJellyfinVisible(true);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);
    }

    void artistModelHidesJellyfinOnlyArtists()
    {
        LibraryDatabase db;
        QVERIFY(db.initialize(m_dir.path() + QStringLiteral("/artists.db")));

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/l.flac");
        local.title = QStringLiteral("Local");
        local.artist = QStringLiteral("Local Artist");
        local.album = QStringLiteral("AL");
        QVERIFY(db.upsertTrack(local).has_value());

        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed");
        stream.artist = QStringLiteral("Remote Artist");
        stream.album = QStringLiteral("AL-R");
        stream.jellyfinId = QStringLiteral("jf-a1");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(db.insertStreamingTrack(stream).has_value());

        QArtistModel model(&db);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);

        db.setJellyfinVisible(false);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 1);

        db.setJellyfinVisible(true);
        spinUntilModelSettled();
        QCOMPARE(model.rowCount(), 2);
    }
};

QTEST_GUILESS_MAIN(TestModels)

#include "test_models.moc"
