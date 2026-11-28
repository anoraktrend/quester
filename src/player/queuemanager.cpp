#include "queuemanager.h"
#include "mediaplayermanager.h"
#include <QSettings>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QDebug>

QueueManager::QueueManager(MediaPlayerManager *player, QObject *parent)
    : QObject(parent)
    , m_player(player)
{
    connect(m_player, &MediaPlayerManager::aboutToFinish, this, [this]() {
        playNext();
    });

    loadQueue();
}

QueueManager::~QueueManager() = default;

QVariantList QueueManager::queue() const
{
    QVariantList list;
    for (const auto &item : m_queue) {
        list.append(itemToMap(item));
    }
    return list;
}

int QueueManager::currentIndex() const
{
    return m_currentIndex;
}

int QueueManager::count() const
{
    return m_queue.size();
}

void QueueManager::addToQueue(const QUrl &url, const QVariantMap &metadata)
{
    QueueItem item;
    item.url = url;
    item.metadata = metadata;
    item.trackId = metadata.value("trackId", -1).toLongLong();

    m_queue.append(item);
    emit queueChanged();

    // If nothing playing, start playback
    if (m_currentIndex == -1 && m_player->state() == MediaPlayerManager::PlaybackState::Stopped) {
        playQueueIndex(0);
    }
}

void QueueManager::addToQueue(const QVariantList &items)
{
    for (const QVariant &v : items) {
        QVariantMap map = v.toMap();
        QUrl url = map.value("url").toUrl();
        if (url.isValid()) {
            QueueItem item;
            item.url = url;
            item.metadata = map;
            item.trackId = map.value("trackId", -1).toLongLong();
            m_queue.append(item);
        }
    }
    emit queueChanged();
}

void QueueManager::removeFromQueue(int index)
{
    if (index < 0 || index >= m_queue.size()) return;

    bool wasCurrent = (index == m_currentIndex);
    bool wasBeforeCurrent = (index < m_currentIndex);

    m_queue.removeAt(index);

    if (wasCurrent) {
        if (m_queue.isEmpty()) {
            m_currentIndex = -1;
            m_player->stop();
        } else {
            // Play next item (which is now at same index)
            if (m_currentIndex >= m_queue.size()) {
                m_currentIndex = m_queue.size() - 1;
            }
            playCurrent();
        }
    } else if (wasBeforeCurrent) {
        m_currentIndex--;
    }

    emit queueChanged();
    emit currentIndexChanged();
}

void QueueManager::clearQueue()
{
    m_queue.clear();
    m_currentIndex = -1;
    m_player->stop();
    emit queueChanged();
    emit currentIndexChanged();
}

void QueueManager::moveItem(int from, int to)
{
    if (from < 0 || from >= m_queue.size() || to < 0 || to >= m_queue.size()) return;
    if (from == to) return;

    m_queue.move(from, to);

    // Adjust current index
    if (from == m_currentIndex) {
        m_currentIndex = to;
        emit currentIndexChanged();
    } else if (from < m_currentIndex && to >= m_currentIndex) {
        m_currentIndex--;
        emit currentIndexChanged();
    } else if (from > m_currentIndex && to <= m_currentIndex) {
        m_currentIndex++;
        emit currentIndexChanged();
    }

    emit queueChanged();
}

void QueueManager::playQueueIndex(int index)
{
    if (index < 0 || index >= m_queue.size()) return;

    m_currentIndex = index;
    playCurrent();
    emit currentIndexChanged();
}

void QueueManager::playNext()
{
    if (m_queue.isEmpty()) return;

    int next = nextIndex();
    if (next != -1) {
        m_currentIndex = next;
        playCurrent();
        emit currentIndexChanged();
    } else {
        // End of queue
        if (m_loopMode == MediaPlayerManager::LoopMode::Queue) {
            m_currentIndex = m_shuffle ? m_shuffleIndices.first() : 0;
            playCurrent();
            emit currentIndexChanged();
        } else {
            m_player->stop();
        }
    }
}

void QueueManager::playPrevious()
{
    if (m_queue.isEmpty()) return;

    int prev = previousIndex();
    if (prev != -1) {
        m_currentIndex = prev;
        playCurrent();
        emit currentIndexChanged();
    } else if (m_loopMode == MediaPlayerManager::LoopMode::Queue) {
        m_currentIndex = m_shuffle ? m_shuffleIndices.last() : m_queue.size() - 1;
        playCurrent();
        emit currentIndexChanged();
    }
}

void QueueManager::setShuffle(bool enabled)
{
    m_shuffle = enabled;
    updateShuffleIndices();

    if (enabled && m_currentIndex != -1) {
        // Find current position in shuffle order
        m_shufflePosition = m_shuffleIndices.indexOf(m_currentIndex);
    }
    emit playbackModeChanged();
}

void QueueManager::setLoopMode(MediaPlayerManager::LoopMode mode)
{
    m_loopMode = mode;
    emit playbackModeChanged();
}

void QueueManager::saveQueue()
{
    QJsonArray array;
    for (const auto &item : m_queue) {
        QJsonObject obj;
        obj["url"] = item.url.toString();
        QJsonObject meta;
        for (auto it = item.metadata.constBegin(); it != item.metadata.constEnd(); ++it) {
            meta[it.key()] = QJsonValue::fromVariant(it.value());
        }
        obj["metadata"] = meta;
        obj["trackId"] = item.trackId;
        array.append(obj);
    }

    QJsonObject root;
    root["queue"] = array;
    root["currentIndex"] = m_currentIndex;
    root["shuffle"] = m_shuffle;
    root["loopMode"] = static_cast<int>(m_loopMode);

    QSettings settings("Quester", "Quester");
    settings.setValue("playbackQueue", QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void QueueManager::loadQueue()
{
    QSettings settings("Quester", "Quester");
    QByteArray data = settings.value("playbackQueue").toByteArray();
    if (data.isEmpty()) return;

    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isNull() || !doc.isObject()) return;

    QJsonObject root = doc.object();
    m_shuffle = root.value("shuffle").toBool(false);
    m_loopMode = static_cast<MediaPlayerManager::LoopMode>(root.value("loopMode").toInt(0));
    m_currentIndex = root.value("currentIndex").toInt(-1);

    QJsonArray array = root.value("queue").toArray();
    for (const QJsonValue &val : array) {
        QJsonObject obj = val.toObject();
        QueueItem item;
        item.url = QUrl(obj.value("url").toString());
        item.trackId = obj.value("trackId").toInt(-1);

        QJsonObject meta = obj.value("metadata").toObject();
        for (auto it = meta.constBegin(); it != meta.constEnd(); ++it) {
            item.metadata[it.key()] = it.value().toVariant();
        }

        m_queue.append(item);
    }

    updateShuffleIndices();
    emit queueChanged();
    emit playbackModeChanged();

    // Restore playback if there was a current item
    if (m_currentIndex != -1 && m_currentIndex < m_queue.size()) {
        playCurrent();
    }
}

void QueueManager::playCurrent()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_queue.size()) return;

    const QueueItem &item = m_queue[m_currentIndex];
    m_player->setQueueManager(this); // Ensure connection

    // Set metadata on player
    // Note: MediaPlayerManager doesn't have setMetadata, we'd need to add it
    // For now, just play the URL
    // m_player->setSource(item.url); // Qt 6.6+
    // m_player->play();

    emit currentItemChanged(itemToMap(item));
}

int QueueManager::nextIndex() const
{
    if (m_queue.isEmpty()) return -1;

    if (m_shuffle) {
        if (m_shufflePosition + 1 < m_shuffleIndices.size()) {
            return m_shuffleIndices[m_shufflePosition + 1];
        }
        return -1; // End of shuffle
    } else {
        if (m_currentIndex + 1 < m_queue.size()) {
            return m_currentIndex + 1;
        }
        return -1;
    }
}

int QueueManager::previousIndex() const
{
    if (m_queue.isEmpty()) return -1;

    if (m_shuffle) {
        if (m_shufflePosition > 0) {
            return m_shuffleIndices[m_shufflePosition - 1];
        }
        return -1;
    } else {
        if (m_currentIndex > 0) {
            return m_currentIndex - 1;
        }
        return -1;
    }
}

void QueueManager::updateShuffleIndices()
{
    m_shuffleIndices.clear();
    if (m_shuffle) {
        m_shuffleIndices.resize(m_queue.size());
        std::iota(m_shuffleIndices.begin(), m_shuffleIndices.end(), 0);
        // Fisher-Yates shuffle
        for (int i = m_shuffleIndices.size() - 1; i > 0; --i) {
            int j = QRandomGenerator::global()->bounded(i + 1);
            std::swap(m_shuffleIndices[i], m_shuffleIndices[j]);
        }
    }
}

QVariantMap QueueManager::itemToMap(const QueueItem &item) const
{
    QVariantMap map = item.metadata;
    map["url"] = item.url.toString();
    map["trackId"] = item.trackId;
    return map;
}