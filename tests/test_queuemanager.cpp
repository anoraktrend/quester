#include <QtTest>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "library/jellyfinclient.h"
#include "library/librarydatabase.h"
#include "player/mediaplayermanager.h"
#include "player/queuemanager.h"

// Playback resolution: a queued track plays its local file when the file
// exists, otherwise the Jellyfin stream of the mapped item.
class TestQueueManager : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    LibraryDatabase *m_db = nullptr;
    MediaPlayerManager *m_player = nullptr;
    QueueManager *m_queue = nullptr;

    LibraryDatabase::Track addMappedTrack(const QString &fileName, const QString &jellyfinId)
    {
        LibraryDatabase::Track track;
        track.filePath = m_dir.path() + QLatin1Char('/') + fileName;
        track.title = fileName;
        track.artist = QStringLiteral("A");
        track.album = QStringLiteral("AL");
        track.jellyfinId = jellyfinId;
        track.jellyfinServer = QStringLiteral("https://s");
        const auto id = m_db->upsertTrack(track);
        if (id.has_value()) {
            track.id = *id;
        }
        return track;
    }

private slots:
    void init()
    {
        m_db = new LibraryDatabase(this);
        QVERIFY(m_db->initialize(m_dir.path() + QStringLiteral("/")
                                 + QString::fromLatin1(QTest::currentTestFunction())
                                 + QStringLiteral(".db")));
        m_player = new MediaPlayerManager(this);
        m_queue = new QueueManager(m_player, m_db, this);
    }

    void cleanup()
    {
        delete m_queue;
        delete m_player;
        delete m_db;
        m_queue = nullptr;
        m_player = nullptr;
        m_db = nullptr;
    }

    void resolverPrefersExistingLocalFile()
    {
        const LibraryDatabase::Track track =
            addMappedTrack(QStringLiteral("existing.flac"), QStringLiteral("jf-1"));
        QFile file(track.filePath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("audio");
        file.close();

        QSignalSpy spy(m_player, &MediaPlayerManager::currentMediaChanged);
        m_queue->playNow(QUrl::fromLocalFile(track.filePath),
                         {{QStringLiteral("trackId"), track.id},
                          {QStringLiteral("jellyfinId"), QStringLiteral("jf-1")}});

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toUrl(), QUrl::fromLocalFile(track.filePath));
    }

    void resolverFallsBackToStreamWhenFileMissing()
    {
        const LibraryDatabase::Track track =
            addMappedTrack(QStringLiteral("missing.flac"), QStringLiteral("jf-2"));

        QSignalSpy spy(m_player, &MediaPlayerManager::currentMediaChanged);
        m_queue->playNow(QUrl::fromLocalFile(track.filePath),
                         {{QStringLiteral("trackId"), track.id},
                          {QStringLiteral("jellyfinId"), QStringLiteral("jf-2")}});

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toUrl(),
                 JellyfinClient::buildStreamUrl(QStringLiteral("https://s"),
                                                QStringLiteral("jf-2")));
    }

    void resolverResolvesJellyfinScheme()
    {
        LibraryDatabase::Track stream;
        stream.title = QStringLiteral("Streamed");
        stream.artist = QStringLiteral("A");
        stream.album = QStringLiteral("AL");
        stream.jellyfinId = QStringLiteral("abc");
        stream.jellyfinServer = QStringLiteral("https://s");
        QVERIFY(m_db->insertStreamingTrack(stream).has_value());

        QSignalSpy spy(m_player, &MediaPlayerManager::currentMediaChanged);
        m_queue->playNow(QUrl(QStringLiteral("jellyfin://abc")), QVariantMap());

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toUrl(),
                 JellyfinClient::buildStreamUrl(QStringLiteral("https://s"),
                                                QStringLiteral("abc")));
    }

    void resolverLeavesUnknownUrlsUntouched()
    {
        const QUrl url = QUrl::fromLocalFile(m_dir.path() + QStringLiteral("/nowhere.flac"));

        QSignalSpy spy(m_player, &MediaPlayerManager::currentMediaChanged);
        m_queue->playNow(url, QVariantMap());

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toUrl(), url);
    }
};

QTEST_GUILESS_MAIN(TestQueueManager)

#include "test_queuemanager.moc"
