#ifndef QUEUEMANAGER_H
#define QUEUEMANAGER_H

#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QVariantList>
#include "mediaplayermanager.h"

class QueueManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(int count READ count NOTIFY queueChanged)

public:
    explicit QueueManager(MediaPlayerManager *player, QObject *parent = nullptr);
    ~QueueManager() override;

    struct QueueItem {
        QUrl url;
        QVariantMap metadata; // title, artist, album, duration, coverArtPath, etc.
        qint64 trackId = -1;  // Database track ID
    };

    QVariantList queue() const;
    int currentIndex() const;
    int count() const;

    // Queue operations
    Q_INVOKABLE void addToQueue(const QUrl &url, const QVariantMap &metadata = {});
    Q_INVOKABLE void addToQueue(const QVariantList &items);
    Q_INVOKABLE void removeFromQueue(int index);
    Q_INVOKABLE void clearQueue();
    Q_INVOKABLE void moveItem(int from, int to);
    Q_INVOKABLE void playQueueIndex(int index);
    Q_INVOKABLE void playNext();
    Q_INVOKABLE void playPrevious();

    // Shuffle/Repeat
    Q_INVOKABLE void setShuffle(bool enabled);
    Q_INVOKABLE void setLoopMode(MediaPlayerManager::LoopMode mode);

    // Persistence
    Q_INVOKABLE void saveQueue();
    Q_INVOKABLE void loadQueue();

Q_SIGNALS:
    void queueChanged();
    void currentIndexChanged();
    void currentItemChanged(const QVariantMap &item);
    void playbackModeChanged();

private:
    MediaPlayerManager *m_player;
    QList<QueueItem> m_queue;
    int m_currentIndex = -1;
    bool m_shuffle = false;
    MediaPlayerManager::LoopMode m_loopMode = MediaPlayerManager::LoopMode::Off;
    QList<int> m_shuffleIndices;
    int m_shufflePosition = -1;

    void playCurrent();
    void updateShuffleIndices();
    int nextIndex() const;
    int previousIndex() const;
    QVariantMap itemToMap(const QueueItem &item) const;
};

#endif // QUEUEMANAGER_H