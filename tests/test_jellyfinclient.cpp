#include <QtTest>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "fakeserver.h"
#include "library/jellyfinclient.h"

class TestJellyfinClient : public QObject {
    Q_OBJECT

    // Owner-directed: the network tests run against the real local Jellyfin
    // instance (same server as jellyfin.helltop.net, exposed on localhost).
    static constexpr const char *kRealServer = "http://127.0.0.1:8096";
    static constexpr const char *kRealUser = "test";
    static constexpr const char *kRealPassword = "test";

    QTemporaryDir m_dir;
    FakeServer *m_server = nullptr;
    JellyfinClient *m_client = nullptr;
    LibraryDatabase *m_db = nullptr;

    static void spinUntil(std::function<bool()> condition, int timeoutMs = 5000)
    {
        QElapsedTimer timer;
        timer.start();
        while (!condition() && timer.elapsed() < timeoutMs) {
            QTest::qWait(10);
        }
    }

    static bool realServerReachable()
    {
        QNetworkAccessManager nam;
        QNetworkRequest req(QUrl(QString::fromLatin1(kRealServer) + QStringLiteral("/System/Info/Public")));
        req.setTransferTimeout(3000);
        auto *reply = nam.get(req);
        QElapsedTimer timer;
        timer.start();
        while (!reply->isFinished() && timer.elapsed() < 3000) {
            QTest::qWait(20);
        }
        const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        return ok;
    }

    void startClient()
    {
        m_server = new FakeServer(this);
        m_client = new JellyfinClient(nullptr, this);
    }

    void cleanupClient()
    {
        // Immediate deletion (no deleteLater): deferred teardown interleaves
        // the previous test's in-flight work into the next test's database.
        delete m_client;
        m_client = nullptr;
        delete m_db;
        m_db = nullptr;
        delete m_server;
        m_server = nullptr;
    }

    // Enqueues the fixed fixture catalog: one album (with cover) + two Audio
    // items, the first carrying a MusicBrainz track id.
    void enqueueCatalog(const QList<QByteArray> &trackIds)
    {
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"alA\",\"Name\":\"Album A\","
                                   "\"Type\":\"MusicAlbum\",\"ProductionYear\":1984,"
                                   "\"ImageTags\":{\"Primary\":\"t1\"}}],\"TotalRecordCount\":1}"));
        m_server->enqueue(200, QByteArrayLiteral("\x89PNG-fake-cover"));
        QJsonArray tracks;
        for (const QByteArray &id : trackIds) {
            QJsonObject track{{QStringLiteral("Id"), QString::fromUtf8(id)},
                              {QStringLiteral("Name"),
                               id == QByteArrayLiteral("tr1") ? QStringLiteral("Song One")
                                                              : QStringLiteral("Song Two")},
                              {QStringLiteral("Type"), QStringLiteral("Audio")},
                              {QStringLiteral("AlbumId"), QStringLiteral("alA")},
                              {QStringLiteral("Album"), QStringLiteral("Album A")},
                              {QStringLiteral("IndexNumber"),
                               id == QByteArrayLiteral("tr1") ? 1 : 2},
                              {QStringLiteral("RunTimeTicks"), static_cast<qint64>(600000000)},
                              {QStringLiteral("ProductionYear"), 1984}};
            QJsonArray artistItems;
            artistItems.append(QJsonObject{{QStringLiteral("Name"), QStringLiteral("Artist X")}});
            track.insert(QStringLiteral("ArtistItems"), artistItems);
            QJsonArray albumArtists;
            albumArtists.append(QJsonObject{{QStringLiteral("Name"), QStringLiteral("Artist X")}});
            track.insert(QStringLiteral("AlbumArtists"), albumArtists);
            if (id == QByteArrayLiteral("tr1")) {
                track.insert(QStringLiteral("ProviderIds"),
                             QJsonObject{{QStringLiteral("MusicBrainzTrack"),
                                          QStringLiteral("mbt1")}});
            }
            tracks.append(track);
        }
        QJsonObject page{{QStringLiteral("Items"), tracks},
                         {QStringLiteral("TotalRecordCount"), static_cast<int>(tracks.size())}};
        m_server->enqueue(200, QJsonDocument(page).toJson());
    }

    void enqueueAuth()
    {
        m_server->enqueue(
            200, QByteArrayLiteral(
                     "{\"AccessToken\":\"tok1\",\"User\":{\"Id\":\"u1\",\"Name\":\"test\"}}"));
    }

    void startSyncTest()
    {
        // Unique database file per test — tests must not share state.
        static int syncTestCounter = 0;
        ++syncTestCounter;
        m_db = new LibraryDatabase(this);
        QVERIFY(m_db->initialize(m_dir.path() + QStringLiteral("/sync-%1.db")
                                     .arg(syncTestCounter)));
        m_server = new FakeServer(this);
        m_client = new JellyfinClient(m_db, this);
    }

    int trackCount() const { return m_db ? scalarCount(*m_db, QStringLiteral("tracks")) : -1; }

    static int scalarCount(const LibraryDatabase &db, const QString &table)
    {
        QSqlQuery q(db.m_db);
        if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table)) || !q.next()) {
            return -1;
        }
        return q.value(0).toInt();
    }

private slots:
    void initTestCase()
    {
        // Isolate QSettings: config files land in the temp dir, not the
        // developer's real ~/.config.
        QStandardPaths::setTestModeEnabled(true);
        qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    }

    void init()
    {
        // Per-test QSettings isolation: without this, a client constructed by
        // test N restores the session test N-1 saved (token, dead fake URL).
        QCoreApplication::setOrganizationName(QStringLiteral("QuesterTests"));
        QCoreApplication::setApplicationName(QString::fromLatin1(QTest::currentTestFunction()));
    }

    void cleanup()
    {
        cleanupClient();
    }

    void mediaBrowserHeaderFormat()
    {
        const QByteArray noToken =
            JellyfinClient::mediaBrowserHeader(QStringLiteral("dev1"),
                                               QStringLiteral("CachyOS Linux"),
                                               QStringLiteral("1.0.0"), QString());
        QVERIFY(noToken.contains("Client=\"Quester\""));
        QVERIFY(noToken.contains("DeviceId=\"dev1\""));
        QVERIFY(noToken.contains("Version=\"1.0.0\""));
        QVERIFY(!noToken.contains("Token"));

        const QByteArray withToken =
            JellyfinClient::mediaBrowserHeader(QStringLiteral("dev1"),
                                               QStringLiteral("CachyOS Linux"),
                                               QStringLiteral("1.0.0"), QStringLiteral("tok"));
        QVERIFY(withToken.contains("Token=\"tok\""));
    }

    void mediaBrowserHeaderSanitizesNonAscii()
    {
        const QByteArray header =
            JellyfinClient::mediaBrowserHeader(QStringLiteral("dev1"),
                                               QStringLiteral("CachyOS 🎵 Linux"),
                                               QStringLiteral("1.0.0"), QString());
        for (char c : header) {
            QVERIFY2(quint8(c) <= 0x7F, "header must stay pure ASCII");
        }
        QVERIFY(header.contains("CachyOS"));
        QVERIFY(header.contains("Linux"));
        QVERIFY(header.contains("DeviceId=\"dev1\""));
    }

    void buildStreamUrlHandlesTrailingSlashAndBasePath()
    {
        const QUrl url = JellyfinClient::buildStreamUrl(QStringLiteral("https://jf.example.org/jf/"),
                                                        QStringLiteral("abc"));
        QCOMPARE(url.toString(),
                 QStringLiteral("https://jf.example.org/jf/Audio/abc/stream?Static=true"));
        QVERIFY(!url.toString().contains(QLatin1String("api_key"), Qt::CaseInsensitive));
        QVERIFY(!url.toString().contains(QLatin1String("ApiKey"), Qt::CaseInsensitive));

        // No trailing slash → same result.
        const QUrl plain =
            JellyfinClient::buildStreamUrl(QStringLiteral("https://jf.example.org"),
                                           QStringLiteral("abc"));
        QCOMPARE(plain.toString(),
                 QStringLiteral("https://jf.example.org/Audio/abc/stream?Static=true"));
    }

    void buildImageUrlShape()
    {
        const QUrl url = JellyfinClient::buildImageUrl(QStringLiteral("https://jf.example.org/"),
                                                       QStringLiteral("abc"));
        QCOMPARE(url.toString(),
                 QStringLiteral(
                     "https://jf.example.org/Items/abc/Images/Primary?maxWidth=500&quality=90"));
    }

    void parseItemsMapsProviderIdsAndTicks()
    {
        QJsonObject item;
        item.insert(QStringLiteral("Id"), QStringLiteral("it1"));
        item.insert(QStringLiteral("Name"), QStringLiteral("Song"));
        item.insert(QStringLiteral("Type"), QStringLiteral("Audio"));
        item.insert(QStringLiteral("AlbumId"), QStringLiteral("al1"));
        item.insert(QStringLiteral("Album"), QStringLiteral("AlbumName"));
        item.insert(QStringLiteral("IndexNumber"), 7);
        item.insert(QStringLiteral("ParentIndexNumber"), 1);
        item.insert(QStringLiteral("RunTimeTicks"), static_cast<qint64>(2500000000));
        item.insert(QStringLiteral("ProductionYear"), 1984);

        QJsonArray artistItems;
        artistItems.append(QJsonObject{{QStringLiteral("Name"), QStringLiteral("Artist A")}});
        item.insert(QStringLiteral("ArtistItems"), artistItems);
        QJsonArray albumArtists;
        albumArtists.append(QJsonObject{{QStringLiteral("Name"), QStringLiteral("Album Artist A")}});
        item.insert(QStringLiteral("AlbumArtists"), albumArtists);
        item.insert(QStringLiteral("Genres"), QJsonArray{QStringLiteral("City Pop")});
        item.insert(QStringLiteral("ImageTags"),
                    QJsonObject{{QStringLiteral("Primary"), QStringLiteral("tag123")}});
        item.insert(QStringLiteral("ProviderIds"),
                    QJsonObject{{QStringLiteral("MusicBrainzTrack"), QStringLiteral("mbt1")},
                                {QStringLiteral("MusicBrainzAlbum"), QStringLiteral("mba1")}});

        const auto items = JellyfinClient::parseItems(QJsonArray{item});
        QCOMPARE(items.size(), 1);
        const JellyfinItem &parsed = items.first();
        QCOMPARE(parsed.id, QStringLiteral("it1"));
        QCOMPARE(parsed.name, QStringLiteral("Song"));
        QCOMPARE(parsed.type, QStringLiteral("Audio"));
        QCOMPARE(parsed.albumId, QStringLiteral("al1"));
        QCOMPARE(parsed.albumName, QStringLiteral("AlbumName"));
        QCOMPARE(parsed.artistName, QStringLiteral("Artist A"));
        QCOMPARE(parsed.albumArtistName, QStringLiteral("Album Artist A"));
        QCOMPARE(parsed.trackNumber, 7);
        QCOMPARE(parsed.discNumber, 1);
        QCOMPARE(parsed.productionYear, 1984);
        QCOMPARE(parsed.runTimeTicks, qint64(2500000000));
        QCOMPARE(parsed.genre, QStringLiteral("City Pop"));
        QCOMPARE(parsed.imageTag, QStringLiteral("tag123"));
        QCOMPARE(parsed.providerIds.value(QStringLiteral("MusicBrainzTrack")).toString(),
                 QStringLiteral("mbt1"));
        QCOMPARE(parsed.providerIds.value(QStringLiteral("MusicBrainzAlbum")).toString(),
                 QStringLiteral("mba1"));
    }

    void authenticatePersistsCredentials()
    {
        if (!realServerReachable()) {
            QSKIP("Jellyfin test server not reachable");
        }

        startClient();
        m_client->connectToServer(QString::fromLatin1(kRealServer),
                                  QString::fromLatin1(kRealUser),
                                  QString::fromLatin1(kRealPassword));
        spinUntil([this] { return m_client->connected(); }, 10000);
        QVERIFY(m_client->connected());

        QVERIFY(!m_client->username().isEmpty());
        QSettings settings;
        settings.beginGroup(QStringLiteral("jellyfin"));
        QVERIFY(!settings.value(QStringLiteral("token")).toString().isEmpty());
        QVERIFY(!settings.value(QStringLiteral("userId")).toString().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("username")).toString(),
                 QString::fromLatin1(kRealUser));
        QVERIFY(!settings.value(QStringLiteral("deviceId")).toString().isEmpty());
    }

    void syncTriggersAfterConnect()
    {
        if (!realServerReachable()) {
            QSKIP("Jellyfin test server not reachable");
        }

        // The real catalog is thousands of items — a full sync takes minutes.
        // Verify the real flow gets going (auth + catalog pages arriving),
        // then cancel via disconnect; full-chain correctness is covered by
        // the fake-server tests.
        startClient();
        QSignalSpy progressSpy(m_client, &JellyfinClient::syncProgress);

        m_client->connectToServer(QString::fromLatin1(kRealServer),
                                  QString::fromLatin1(kRealUser),
                                  QString::fromLatin1(kRealPassword));
        spinUntil([this, &progressSpy] { return m_client->connected() && progressSpy.count() > 0; },
                  60000);
        QVERIFY(m_client->connected());
        QVERIFY(progressSpy.count() > 0); // real catalog pages were fetched

        m_client->disconnectFromServer();
        QVERIFY(!m_client->connected());
    }

    void syncPopulatesCatalogWithStreamingRows()
    {
        startSyncTest();

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/songone.flac");
        local.title = QStringLiteral("Song One");
        local.artist = QStringLiteral("Artist X");
        local.album = QStringLiteral("Album A");
        local.albumArtist = QStringLiteral("Artist X");
        local.musicBrainzTrackId = QStringLiteral("mbt1");
        local.playCount = 7;
        QVERIFY(m_db->upsertTrack(local).has_value());

        enqueueAuth();
        enqueueCatalog({QByteArrayLiteral("tr1"), QByteArrayLiteral("tr2")});

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QVERIFY(finishedSpy.first().at(0).toBool());

        // tr1 linked to the pre-existing local row — file and history intact.
        const auto mapped = m_db->getTrackByJellyfinId(QStringLiteral("tr1"));
        QVERIFY(mapped.has_value());
        QCOMPARE(mapped->filePath, local.filePath);
        QCOMPARE(mapped->playCount, 7);

        // tr2 became a streaming row with a cached cover from the album item.
        const auto streamed = m_db->getTrackByJellyfinId(QStringLiteral("tr2"));
        QVERIFY(streamed.has_value());
        QVERIFY(streamed->filePath.isEmpty());
        QVERIFY(!streamed->coverArtPath.isEmpty());
        // Covers follow the file:// URL convention shared with local rows.
        QCOMPARE(QUrl(streamed->coverArtPath).scheme(), QStringLiteral("file"));
        QVERIFY(QFile::exists(QUrl(streamed->coverArtPath).toLocalFile()));
        QCOMPARE(trackCount(), 2);

        bool sawAlbumsQuery = false;
        bool sawTracksQuery = false;
        for (const auto &request : m_server->requests()) {
            if (request.first.contains(QLatin1String("IncludeItemTypes=MusicAlbum"))) {
                sawAlbumsQuery = true;
            }
            if (request.first.contains(QLatin1String("IncludeItemTypes=Audio"))) {
                sawTracksQuery = true;
            }
        }
        QVERIFY(sawAlbumsQuery);
        QVERIFY(sawTracksQuery);
    }

    void resyncIsIdempotent()
    {
        startSyncTest();

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/songone.flac");
        local.title = QStringLiteral("Song One");
        local.artist = QStringLiteral("Artist X");
        local.album = QStringLiteral("Album A");
        local.musicBrainzTrackId = QStringLiteral("mbt1");
        local.playCount = 7;
        QVERIFY(m_db->upsertTrack(local).has_value());

        enqueueAuth();
        enqueueCatalog({QByteArrayLiteral("tr1"), QByteArrayLiteral("tr2")});
        enqueueCatalog({QByteArrayLiteral("tr1"), QByteArrayLiteral("tr2")}); // second sync

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QCOMPARE(trackCount(), 2);

        m_client->syncLibrary();
        spinUntil([&finishedSpy] { return finishedSpy.count() > 1; }, 10000);
        QCOMPARE(trackCount(), 2);                                      // no duplicates
        QCOMPARE(m_db->getTrackByJellyfinId(QStringLiteral("tr1"))->playCount, 7);
        QCOMPARE(m_db->getTrackByJellyfinId(QStringLiteral("tr2"))->playCount, 0);
    }

    void syncRemovesStaleStreamingRows()
    {
        startSyncTest();

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/songone.flac");
        local.title = QStringLiteral("Song One");
        local.artist = QStringLiteral("Artist X");
        local.album = QStringLiteral("Album A");
        local.musicBrainzTrackId = QStringLiteral("mbt1");
        QVERIFY(m_db->upsertTrack(local).has_value());

        enqueueAuth();
        enqueueCatalog({QByteArrayLiteral("tr1"), QByteArrayLiteral("tr2"),
                        QByteArrayLiteral("tr3")});
        enqueueCatalog({QByteArrayLiteral("tr1"), QByteArrayLiteral("tr2")}); // tr3 removed

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QCOMPARE(trackCount(), 3); // local + streaming tr2 + streaming tr3 (tr1 mapped onto local)

        m_client->syncLibrary();
        spinUntil([&finishedSpy] { return finishedSpy.count() > 1; }, 10000);
        QVERIFY(m_db->getTrackByJellyfinId(QStringLiteral("tr1")).has_value());
        QVERIFY(m_db->getTrackByJellyfinId(QStringLiteral("tr2")).has_value());
        QVERIFY(!m_db->getTrackByJellyfinId(QStringLiteral("tr3")).has_value());
        QCOMPARE(trackCount(), 2); // local/mapped tr1 + streaming tr2
    }

    void syncInheritsAlbumGroupingFields()
    {
        startSyncTest();

        LibraryDatabase::Track local;
        local.filePath = m_dir.path() + QStringLiteral("/yuuutsu.flac");
        local.title = QStringLiteral("Dilemma: Nijugo Sai No Yuutsu");
        local.artist = QStringLiteral("亜蘭知子");
        local.album = QStringLiteral("浮遊空間");
        local.albumArtist = QStringLiteral("亜蘭知子");
        local.year = 1984;
        local.musicBrainzAlbumId = QStringLiteral("mba1");
        QVERIFY(m_db->upsertTrack(local).has_value());

        enqueueAuth();
        // Album alB has no ImageTags → no cover request: exactly three
        // responses are queued for three requests.
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"alB\",\"Name\":\"浮遊空間\","
                                   "\"Type\":\"MusicAlbum\"}],\"TotalRecordCount\":1}"));
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"trX\",\"Name\":\"Hito Natsu\","
                                   "\"Type\":\"Audio\",\"AlbumId\":\"alB\",\"Album\":\"浮遊空間\","
                                   "\"ArtistItems\":[{\"Name\":\"亜蘭知子\"}],"
                                   "\"AlbumArtists\":[{\"Name\":\"亜蘭知子\"}],"
                                   "\"IndexNumber\":6}],\"TotalRecordCount\":1}"));

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QVERIFY(finishedSpy.first().at(0).toBool());

        const auto streamed = m_db->getTrackByJellyfinId(QStringLiteral("trX"));
        QVERIFY(streamed.has_value());
        QCOMPARE(streamed->year, 1984);                                  // inherited
        QCOMPARE(streamed->musicBrainzAlbumId, QStringLiteral("mba1"));  // inherited
        QCOMPARE(scalarCount(*m_db, QStringLiteral("tracks")), 2);
        QSqlQuery q(m_db->m_db);
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM albums WHERE album = '浮遊空間'")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);                                 // one album tile
    }

    void syncHandlesTaglessItems()
    {
        // Game OSTs etc. arrive with no artist/album metadata at all — the
        // item's string fields are missing, not empty. The row must still
        // insert (NOT NULL columns get '' — a null QString binds as NULL).
        startSyncTest();

        enqueueAuth();
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[],\"TotalRecordCount\":0}"));
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"trT\",\"Name\":\"01. Cavestorytext\","
                                   "\"Type\":\"Audio\",\"RunTimeTicks\":500000000}],"
                                   "\"TotalRecordCount\":1}"));

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QVERIFY(finishedSpy.first().at(0).toBool());

        const auto streamed = m_db->getTrackByJellyfinId(QStringLiteral("trT"));
        QVERIFY(streamed.has_value());
        QCOMPARE(streamed->title, QStringLiteral("01. Cavestorytext"));
        QCOMPARE(streamed->artist, QStringLiteral(""));
        QCOMPARE(streamed->album, QStringLiteral(""));
        QCOMPARE(trackCount(), 1);
    }

    void reauthenticatesOnceOn401()
    {
        startSyncTest();

        enqueueAuth();
        m_server->enqueue(401, QByteArrayLiteral("{\"error\":\"token expired\"}"));
        enqueueAuth();
        enqueueCatalog({QByteArrayLiteral("tr1")});

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QVERIFY(finishedSpy.first().at(0).toBool());

        int authRequests = 0;
        for (const auto &request : m_server->requests()) {
            if (request.first.endsWith(QStringLiteral("/Users/AuthenticateByName"))) {
                ++authRequests;
            }
        }
        QCOMPARE(authRequests, 2);
    }

    void reconnectDuringStalledSyncRecovers()
    {
        startSyncTest();

        enqueueAuth();
        // The first sync's album request hangs for 3 seconds (slow server).
        m_server->setNextDelay(3000);
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"alA\",\"Name\":\"Album A\","
                                   "\"Type\":\"MusicAlbum\"}],\"TotalRecordCount\":1}"));

        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([this] { return m_client->syncing(); }, 5000);
        QVERIFY(m_client->syncing());

        // Reconnecting mid-flight must reset the wedged sync state and let
        // the new session's sync run to completion (the stale reply is
        // dropped by its generation guard).
        enqueueAuth();
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"alB\",\"Name\":\"Album B\","
                                   "\"Type\":\"MusicAlbum\"}],\"TotalRecordCount\":1}"));
        m_server->enqueue(200, QByteArrayLiteral(
                                   "{\"Items\":[{\"Id\":\"tr1\",\"Name\":\"Song One\","
                                   "\"Type\":\"Audio\",\"AlbumId\":\"alB\",\"Album\":\"Album B\","
                                   "\"ArtistItems\":[{\"Name\":\"Artist X\"}],"
                                   "\"AlbumArtists\":[{\"Name\":\"Artist X\"}],"
                                   "\"IndexNumber\":1}],\"TotalRecordCount\":1}"));

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 10000);
        QCOMPARE(finishedSpy.count(), 1); // sync #1 was cancelled, not finished
        QVERIFY(finishedSpy.first().at(0).toBool());
        QVERIFY(!m_client->syncing());
        QCOMPARE(trackCount(), 1);
    }

    void authWithoutTokenFailsLoudly()
    {
        startSyncTest();
        // A captive-portal-shaped 200: valid JSON, no AccessToken. The client
        // must fail the connect loudly instead of looping 401→re-auth forever.
        m_server->enqueue(200, QByteArrayLiteral("{\"User\":{\"Id\":\"u1\",\"Name\":\"test\"}}"));

        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        m_client->connectToServer(m_server->baseUrl(), QStringLiteral("test"),
                                  QStringLiteral("test"));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 5000);
        QCOMPARE(finishedSpy.count(), 1);
        QVERIFY(!finishedSpy.first().at(0).toBool());

        int authRequests = 0;
        for (const auto &request : m_server->requests()) {
            if (request.first.endsWith(QStringLiteral("/Users/AuthenticateByName"))) {
                ++authRequests;
            }
        }
        QCOMPARE(authRequests, 1);
        QVERIFY(!m_client->connected());
    }
};

QTEST_GUILESS_MAIN(TestJellyfinClient)

#include "test_jellyfinclient.moc"
