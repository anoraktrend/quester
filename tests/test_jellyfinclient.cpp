#include <QtTest>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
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
        if (m_client) {
            m_client->deleteLater();
            m_client = nullptr;
        }
        if (m_server) {
            m_server->deleteLater();
            m_server = nullptr;
        }
    }

private slots:
    void initTestCase()
    {
        // Isolate QSettings: config files land in the temp dir, not the
        // developer's real ~/.config.
        QStandardPaths::setTestModeEnabled(true);
        qputenv("XDG_CONFIG_HOME", m_dir.path().toUtf8());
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

        startClient();
        QSignalSpy finishedSpy(m_client, &JellyfinClient::syncFinished);
        QSignalSpy syncingSpy(m_client, &JellyfinClient::syncingChanged);

        m_client->connectToServer(QString::fromLatin1(kRealServer),
                                  QString::fromLatin1(kRealUser),
                                  QString::fromLatin1(kRealPassword));
        spinUntil([&finishedSpy] { return finishedSpy.count() > 0; }, 15000);
        QVERIFY(finishedSpy.count() >= 1);
        QVERIFY(finishedSpy.first().at(0).toBool());
        QVERIFY(!m_client->syncing());
        QVERIFY(syncingSpy.count() >= 2); // true then false
    }
};

QTEST_GUILESS_MAIN(TestJellyfinClient)

#include "test_jellyfinclient.moc"
