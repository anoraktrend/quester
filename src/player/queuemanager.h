#ifndef QUEUEMANAGER_H
#define QUEUEMANAGER_H

#include <QObject>
#include <QUrl>
#include <QHash>
#include <QVariantMap>
#include <QVariantList>
#include <QVector>
#include <QSet>
#include "mediaplayermanager.h"

class GistAudioAnalyzer;
class LibraryDatabase;

class QueueManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(QVariantList playOrder READ playOrder NOTIFY playOrderChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(int nextQueueIndex READ nextQueueIndex NOTIFY nextQueueIndexChanged)
    Q_PROPERTY(int playOrderPosition READ playOrderPosition NOTIFY currentIndexChanged)
    Q_PROPERTY(int count READ count NOTIFY queueChanged)
    Q_PROPERTY(bool shuffle READ shuffle NOTIFY playbackModeChanged)
    Q_PROPERTY(int shuffleAlgorithm READ shuffleAlgorithm NOTIFY shuffleAlgorithmChanged)
    Q_PROPERTY(int albumInterleaveMaxRun READ albumInterleaveMaxRun NOTIFY albumInterleaveMaxRunChanged)
    Q_PROPERTY(bool gistShuffleEnabled READ gistShuffleEnabled WRITE setGistShuffleEnabled NOTIFY gistShuffleEnabledChanged)
    Q_PROPERTY(bool gistScanInProgress READ gistScanInProgress NOTIFY gistScanProgressChanged)
    Q_PROPERTY(int gistScanCompleted READ gistScanCompleted NOTIFY gistScanProgressChanged)
    Q_PROPERTY(int gistScanTotal READ gistScanTotal NOTIFY gistScanProgressChanged)
    Q_PROPERTY(int loopMode READ loopMode NOTIFY playbackModeChanged)

public:
    enum class ShuffleAlgorithm {
        SpotifyDither,
        Random,
        AlbumInterleave,
        GistSimilarity
    };
    Q_ENUM(ShuffleAlgorithm)

    explicit QueueManager(MediaPlayerManager *player, LibraryDatabase *database, QObject *parent = nullptr);
    ~QueueManager() override;

    struct QueueItem {
        QUrl url;
        QVariantMap metadata; // title, artist, album, duration, coverArtPath, etc.
        qint64 trackId = -1;  // Database track ID
    };

    QVariantList queue() const;
    QVariantList playOrder() const;
    int currentIndex() const;
    int nextQueueIndex() const;
    int playOrderPosition() const;
    int count() const;

    // Getters for Q_PROPERTY
    bool shuffle() const;
    int shuffleAlgorithm() const;
    int albumInterleaveMaxRun() const;
    bool gistShuffleEnabled() const;
    bool gistScanInProgress() const;
    int gistScanCompleted() const;
    int gistScanTotal() const;
    int loopMode() const;

    // Queue operations
    Q_INVOKABLE void addToQueue(const QUrl &url, const QVariantMap &metadata = {});
    Q_INVOKABLE void addToQueue(const QVariantList &items);
    // Replace the queue with a single item and start playing it immediately.
    // Keeps MPRIS/now-playing metadata attached to directly-initiated playback.
    Q_INVOKABLE void playNow(const QUrl &url, const QVariantMap &metadata = {});
    // Replace the queue with a list of items (e.g. a whole album) and play the first.
    Q_INVOKABLE void playNowList(const QVariantList &items);
    Q_INVOKABLE void removeFromQueue(int index);
    Q_INVOKABLE void clearQueue();
    Q_INVOKABLE void moveItem(int from, int to);
    Q_INVOKABLE void playQueueIndex(int index);
    Q_INVOKABLE void playQueueOrderIndex(int index);
    Q_INVOKABLE bool setNextTrack(int queueIndex);
    Q_INVOKABLE void playNext();
    Q_INVOKABLE void playPrevious();

    // Shuffle/Repeat
    Q_INVOKABLE void setShuffle(bool enabled);
    Q_INVOKABLE void setShuffleAlgorithm(int algorithm);
    Q_INVOKABLE void setAlbumInterleaveMaxRun(int maxRun);
    Q_INVOKABLE void setGistShuffleEnabled(bool enabled);
    Q_INVOKABLE void scanGistFeatures();
    Q_INVOKABLE void setLoopMode(MediaPlayerManager::LoopMode mode);

    // Persistence
    Q_INVOKABLE void saveQueue();
    Q_INVOKABLE void loadQueue();

    // Playback URL of the current queue row, re-resolved against the library
    // (a stored Jellyfin item id can go stale). Empty when nothing is playing.
    Q_INVOKABLE QUrl currentPlaybackUrl() const;

Q_SIGNALS:
    void queueChanged();
    void playOrderChanged();
    void currentIndexChanged();
    void nextQueueIndexChanged();
    void currentItemChanged(const QVariantMap &item);
    void playbackModeChanged();
    void shuffleAlgorithmChanged();
    void albumInterleaveMaxRunChanged();
    void gistShuffleEnabledChanged();
    void gistScanProgressChanged();

private:
    MediaPlayerManager *m_player;
    LibraryDatabase *m_database;
    QList<QueueItem> m_queue;
    int m_currentIndex = -1;
    int m_nextQueueIndex = -1;
    bool m_shuffle = false;
    ShuffleAlgorithm m_shuffleAlgorithm = ShuffleAlgorithm::SpotifyDither;
    int m_albumInterleaveMaxRun = 3;
    bool m_gistScanInProgress = false;
    bool m_gistScanEnqueueing = false;
    int m_gistScanCompleted = 0;
    int m_gistScanTotal = 0;
    QSet<QString> m_fullLibraryScanSources;
    MediaPlayerManager::LoopMode m_loopMode = MediaPlayerManager::LoopMode::Off;
    QList<int> m_shuffleIndices;
    int m_shufflePosition = -1;
    GistAudioAnalyzer *m_gistAudioAnalyzer = nullptr;
    QHash<QString, QVector<double>> m_gistFeatures;
    QHash<QString, qint64> m_gistFeatureMtimes;

    void playCurrent();
    QUrl resolvePlaybackUrl(const QueueItem &item) const;
    void updateShuffleIndices();
    void updateGistShuffleIndices();
    void analyzeQueueTracks();
    void onGistFeaturesReady(const QUrl &url, const QVector<double> &features, qint64 sourceMtime);
    void onGistTrackFinished(const QUrl &url, bool success);
    void setGistScanInProgress(bool inProgress);
    bool hasGistFeatures(const QUrl &url);
    void setNextQueueIndex(int index);
    int nextIndex() const;
    int previousIndex() const;
    QVariantMap itemToMap(const QueueItem &item) const;
};

#endif // QUEUEMANAGER_H