#include "queuemanager.h"
#include "mediaplayermanager.h"
#include "gistaudioanalyzer.h"
#include "jellyfinclient.h"
#include "librarydatabase.h"
#include <QFile>
#include <QSettings>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSet>
#include <QDebug>
#include <algorithm>
#include <cmath>

namespace {
QString gistCacheKey(const QUrl &url)
{
    return QFileInfo(url.toLocalFile()).absoluteFilePath();
}
}

QueueManager::QueueManager(MediaPlayerManager *player, LibraryDatabase *database, QObject *parent)
    : QObject(parent)
    , m_player(player)
    , m_database(database)
{
    QSettings settings("Quester", "Quester");
    const int defaultAlgorithm = settings.value("shuffle/gistEnabled", false).toBool()
                                     ? static_cast<int>(ShuffleAlgorithm::GistSimilarity)
                                     : static_cast<int>(ShuffleAlgorithm::SpotifyDither);
    const int storedAlgorithm = settings.value("shuffle/algorithm", defaultAlgorithm).toInt();
    if (storedAlgorithm >= static_cast<int>(ShuffleAlgorithm::SpotifyDither)
        && storedAlgorithm <= static_cast<int>(ShuffleAlgorithm::GistSimilarity)) {
        m_shuffleAlgorithm = static_cast<ShuffleAlgorithm>(storedAlgorithm);
    }
    m_albumInterleaveMaxRun = qMax(1, settings.value("shuffle/albumInterleaveMaxRun", 3).toInt());

    connect(m_player, &MediaPlayerManager::aboutToFinish, this, [this]() {
        playNext();
    });
    connect(this, &QueueManager::queueChanged, this, &QueueManager::playOrderChanged);

    m_gistAudioAnalyzer = new GistAudioAnalyzer(this);
    connect(m_gistAudioAnalyzer,
            &GistAudioAnalyzer::featuresReady,
            this,
            &QueueManager::onGistFeaturesReady);
    connect(m_gistAudioAnalyzer,
            &GistAudioAnalyzer::trackFinished,
            this,
            &QueueManager::onGistTrackFinished);
    connect(m_gistAudioAnalyzer, &GistAudioAnalyzer::queueFinished, this, [this]() {
        if (!m_gistScanEnqueueing) {
            if (!m_fullLibraryScanSources.isEmpty()) {
                m_gistScanCompleted = m_gistScanTotal;
                m_fullLibraryScanSources.clear();
                emit gistScanProgressChanged();
            }
            setGistScanInProgress(false);
        }
        if (m_shuffle && gistShuffleEnabled()) {
            updateShuffleIndices();
            emit playOrderChanged();
        }
    });

    loadQueue();
    if (m_shuffle && gistShuffleEnabled())
        analyzeQueueTracks();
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

QVariantList QueueManager::playOrder() const
{
    QVariantList list;
    list.reserve(m_queue.size());
    const int start = m_shuffle && m_shufflePosition >= 0
                          ? m_shufflePosition : 0;
    for (int i = 0; i < m_queue.size(); ++i) {
        const int orderIndex = m_shuffle && !m_shuffleIndices.isEmpty()
                                   ? (start + i) % m_shuffleIndices.size() : i;
        const int queueIndex = m_shuffle ? m_shuffleIndices.value(orderIndex, i) : i;
        if (queueIndex < 0 || queueIndex >= m_queue.size())
            continue;
        QVariantMap item = itemToMap(m_queue.at(queueIndex));
        item["queueIndex"] = queueIndex;
        list.append(item);
    }
    return list;
}

int QueueManager::currentIndex() const
{
    return m_currentIndex;
}

int QueueManager::nextQueueIndex() const
{
    return m_nextQueueIndex;
}

int QueueManager::playOrderPosition() const
{
    if (!m_shuffle)
        return m_currentIndex;
    return m_shufflePosition >= 0 ? 0 : -1;
}

int QueueManager::count() const
{
    return m_queue.size();
}

bool QueueManager::shuffle() const
{
    return m_shuffle;
}

int QueueManager::shuffleAlgorithm() const
{
    return static_cast<int>(m_shuffleAlgorithm);
}

int QueueManager::albumInterleaveMaxRun() const
{
    return m_albumInterleaveMaxRun;
}

bool QueueManager::gistShuffleEnabled() const
{
    return m_shuffleAlgorithm == ShuffleAlgorithm::GistSimilarity;
}

bool QueueManager::gistScanInProgress() const
{
    return m_gistScanInProgress;
}

int QueueManager::gistScanCompleted() const
{
    return m_gistScanCompleted;
}

int QueueManager::gistScanTotal() const
{
    return m_gistScanTotal;
}

int QueueManager::loopMode() const
{
    return static_cast<int>(m_loopMode);
}

void QueueManager::addToQueue(const QUrl &url, const QVariantMap &metadata)
{
    QueueItem item;
    item.url = url;
    item.metadata = metadata;
    item.trackId = metadata.value("trackId", -1).toLongLong();

    m_queue.append(item);
    if (m_shuffle)
        updateShuffleIndices();
    emit queueChanged();
    analyzeQueueTracks();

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
    if (m_shuffle)
        updateShuffleIndices();
    emit queueChanged();
    analyzeQueueTracks();
}

void QueueManager::playNow(const QUrl &url, const QVariantMap &metadata)
{
    QueueItem item;
    item.url = url;
    item.metadata = metadata;
    item.trackId = metadata.value("trackId", -1).toLongLong();

    m_queue.clear();
    m_queue.append(item);
    m_currentIndex = 0;
    setNextQueueIndex(-1);
    updateShuffleIndices();

    emit queueChanged();
    analyzeQueueTracks();
    playCurrent();
    emit currentIndexChanged();
}

void QueueManager::playNowList(const QVariantList &items)
{
    m_queue.clear();
    setNextQueueIndex(-1);
    for (const QVariant &v : items) {
        QVariantMap map = v.toMap();
        const QUrl url = map.value("url").toUrl().isValid()
                             ? map.value("url").toUrl()
                             : QUrl::fromLocalFile(map.value("filePath").toString());
        if (!url.isValid() || url.isEmpty()) {
            qWarning() << "playNowList: skipping queue item without a usable url/filePath";
            continue;
        }
        QueueItem item;
        item.url = url;
        item.metadata = map;
        item.trackId = map.value("trackId", map.value("id", -1)).toLongLong();
        m_queue.append(item);
    }

    m_currentIndex = m_queue.isEmpty() ? -1 : 0;
    updateShuffleIndices();

    emit queueChanged();
    analyzeQueueTracks();
    if (m_currentIndex >= 0) {
        playCurrent();
        emit currentIndexChanged();
    }
}

void QueueManager::removeFromQueue(int index)
{
    if (index < 0 || index >= m_queue.size()) return;

    bool wasCurrent = (index == m_currentIndex);
    bool wasBeforeCurrent = (index < m_currentIndex);

    m_queue.removeAt(index);
    int adjustedNextQueueIndex = m_nextQueueIndex;
    if (adjustedNextQueueIndex == index)
        adjustedNextQueueIndex = -1;
    else if (adjustedNextQueueIndex > index)
        --adjustedNextQueueIndex;
    if (m_shuffle) {
        m_shuffleIndices.removeAll(index);
        for (int &queueIndex : m_shuffleIndices) {
            if (queueIndex > index)
                --queueIndex;
        }
    }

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
    if (adjustedNextQueueIndex == m_currentIndex)
        adjustedNextQueueIndex = -1;
    setNextQueueIndex(adjustedNextQueueIndex);
    m_shufflePosition = m_shuffle ? m_shuffleIndices.indexOf(m_currentIndex) : -1;

    emit queueChanged();
    emit currentIndexChanged();
}

void QueueManager::clearQueue()
{
    m_queue.clear();
    setNextQueueIndex(-1);
    m_shuffleIndices.clear();
    m_shufflePosition = -1;
    m_currentIndex = -1;
    m_player->stop();
    emit queueChanged();
    emit currentIndexChanged();
}

void QueueManager::moveItem(int from, int to)
{
    if (from < 0 || from >= m_queue.size() || to < 0 || to >= m_queue.size()) return;
    if (from == to) return;

    int adjustedNextQueueIndex = m_nextQueueIndex;
    if (adjustedNextQueueIndex == from) {
        adjustedNextQueueIndex = to;
    } else if (from < to && adjustedNextQueueIndex > from && adjustedNextQueueIndex <= to) {
        --adjustedNextQueueIndex;
    } else if (from > to && adjustedNextQueueIndex >= to && adjustedNextQueueIndex < from) {
        ++adjustedNextQueueIndex;
    }

    m_queue.move(from, to);
    if (m_shuffle) {
        for (int &queueIndex : m_shuffleIndices) {
            if (queueIndex == from) {
                queueIndex = to;
            } else if (from < to && queueIndex > from && queueIndex <= to) {
                --queueIndex;
            } else if (from > to && queueIndex >= to && queueIndex < from) {
                ++queueIndex;
            }
        }
    }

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
    if (adjustedNextQueueIndex == m_currentIndex)
        adjustedNextQueueIndex = -1;
    setNextQueueIndex(adjustedNextQueueIndex);
    m_shufflePosition = m_shuffle ? m_shuffleIndices.indexOf(m_currentIndex) : -1;

    emit queueChanged();
}

void QueueManager::playQueueIndex(int index)
{
    if (index < 0 || index >= m_queue.size()) return;

    if (m_nextQueueIndex >= 0)
        setNextQueueIndex(-1);
    m_currentIndex = index;
    if (m_shuffle)
        m_shufflePosition = m_shuffleIndices.indexOf(index);
    playCurrent();
    if (m_shuffle)
        emit playOrderChanged();
    emit currentIndexChanged();
}

void QueueManager::playQueueOrderIndex(int index)
{
    if (index < 0 || index >= m_queue.size())
        return;

    int queueIndex = index;
    if (m_shuffle) {
        if (m_shuffleIndices.isEmpty())
            return;
        const int start = qMax(0, m_shufflePosition);
        const int shuffleIndex = (start + index) % m_shuffleIndices.size();
        queueIndex = m_shuffleIndices.at(shuffleIndex);
    }

    playQueueIndex(queueIndex);
}

bool QueueManager::setNextTrack(int queueIndex)
{
    if (queueIndex < 0 || queueIndex >= m_queue.size() || queueIndex == m_currentIndex)
        return false;

    setNextQueueIndex(queueIndex);
    return m_nextQueueIndex == queueIndex;
}

void QueueManager::setNextQueueIndex(int index)
{
    if (index < -1 || index >= m_queue.size() || (index >= 0 && index == m_currentIndex))
        return;
    if (m_nextQueueIndex == index)
        return;
    m_nextQueueIndex = index;
    emit nextQueueIndexChanged();
}

void QueueManager::playNext()
{
    if (m_queue.isEmpty()) return;

    int next = nextIndex();
    if (next != -1) {
        if (next == m_nextQueueIndex)
            setNextQueueIndex(-1);
        m_currentIndex = next;
        if (m_shuffle)
            m_shufflePosition = m_shuffleIndices.indexOf(m_currentIndex);
        playCurrent();
        if (m_shuffle)
            emit playOrderChanged();
        emit currentIndexChanged();
    } else {
        // End of queue
        if (m_loopMode == MediaPlayerManager::LoopMode::Queue) {
            m_currentIndex = m_shuffle ? m_shuffleIndices.first() : 0;
            if (m_shuffle)
                m_shufflePosition = 0;
            playCurrent();
            if (m_shuffle)
                emit playOrderChanged();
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
        if (m_shuffle)
            m_shufflePosition = m_shuffleIndices.indexOf(m_currentIndex);
        playCurrent();
        if (m_shuffle)
            emit playOrderChanged();
        emit currentIndexChanged();
    } else if (m_loopMode == MediaPlayerManager::LoopMode::Queue) {
        m_currentIndex = m_shuffle ? m_shuffleIndices.last() : m_queue.size() - 1;
        if (m_shuffle)
            m_shufflePosition = m_shuffleIndices.size() - 1;
        playCurrent();
        if (m_shuffle)
            emit playOrderChanged();
        emit currentIndexChanged();
    }
}

void QueueManager::setShuffle(bool enabled)
{
    if (m_shuffle == enabled)
        return;

    m_shuffle = enabled;
    updateShuffleIndices();
    emit playbackModeChanged();
    emit playOrderChanged();
    if (m_shuffle && gistShuffleEnabled())
        analyzeQueueTracks();
}

void QueueManager::setShuffleAlgorithm(int algorithm)
{
    if (algorithm < static_cast<int>(ShuffleAlgorithm::SpotifyDither)
        || algorithm > static_cast<int>(ShuffleAlgorithm::GistSimilarity)) {
        qWarning() << "Ignoring unsupported shuffle algorithm" << algorithm;
        return;
    }

    const ShuffleAlgorithm nextAlgorithm = static_cast<ShuffleAlgorithm>(algorithm);
    if (m_shuffleAlgorithm == nextAlgorithm)
        return;

    const bool wasGistShuffleEnabled = gistShuffleEnabled();
    m_shuffleAlgorithm = nextAlgorithm;
    QSettings settings("Quester", "Quester");
    settings.setValue("shuffle/algorithm", algorithm);
    settings.setValue("shuffle/gistEnabled", gistShuffleEnabled());
    emit shuffleAlgorithmChanged();
    if (wasGistShuffleEnabled != gistShuffleEnabled())
        emit gistShuffleEnabledChanged();

    if (m_shuffle) {
        updateShuffleIndices();
        emit playOrderChanged();
        if (gistShuffleEnabled())
            analyzeQueueTracks();
    }
}

void QueueManager::setGistShuffleEnabled(bool enabled)
{
    setShuffleAlgorithm(static_cast<int>(enabled ? ShuffleAlgorithm::GistSimilarity
                                                 : ShuffleAlgorithm::SpotifyDither));
}

void QueueManager::setAlbumInterleaveMaxRun(int maxRun)
{
    if (maxRun < 1) {
        qWarning() << "Ignoring unsupported album interleave run length" << maxRun;
        return;
    }
    if (m_albumInterleaveMaxRun == maxRun)
        return;

    m_albumInterleaveMaxRun = maxRun;
    QSettings settings("Quester", "Quester");
    settings.setValue("shuffle/albumInterleaveMaxRun", maxRun);
    emit albumInterleaveMaxRunChanged();
    if (m_shuffle && m_shuffleAlgorithm == ShuffleAlgorithm::AlbumInterleave) {
        updateShuffleIndices();
        emit playOrderChanged();
    }
}

void QueueManager::scanGistFeatures()
{
    if (!m_database) {
        qWarning() << "Cannot scan GIST features without a library database";
        return;
    }
    if (m_gistScanInProgress)
        return;

    const QHash<QString, qint64> cachedMtimes = m_database->getGistAudioFeatureMtimes();
    QList<QUrl> urlsToAnalyze;
    for (const QString &path : m_database->getAllTrackFilePaths()) {
        const QFileInfo file(path);
        if (!file.isFile())
            continue;
        const qint64 mtime = file.lastModified().toMSecsSinceEpoch();
        if (cachedMtimes.value(file.absoluteFilePath(), -1) == mtime)
            continue;
        urlsToAnalyze.append(QUrl::fromLocalFile(file.absoluteFilePath()));
    }

    m_gistScanCompleted = 0;
    m_gistScanTotal = 0;
    m_fullLibraryScanSources.clear();
    emit gistScanProgressChanged();
    m_gistScanEnqueueing = true;
    for (const QUrl &url : urlsToAnalyze) {
        const QString key = gistCacheKey(url);
        m_fullLibraryScanSources.insert(key);
        ++m_gistScanTotal;
        if (!m_gistAudioAnalyzer->enqueue(url)) {
            m_fullLibraryScanSources.remove(key);
            --m_gistScanTotal;
        }
    }
    m_gistScanEnqueueing = false;
    if (!m_gistAudioAnalyzer->isBusy() && !m_fullLibraryScanSources.isEmpty()) {
        m_gistScanCompleted = m_gistScanTotal;
        m_fullLibraryScanSources.clear();
    }
    emit gistScanProgressChanged();
    setGistScanInProgress(m_gistAudioAnalyzer->isBusy());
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
    root["nextQueueIndex"] = m_nextQueueIndex;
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

    const int nextQueueIndex = root.value("nextQueueIndex").toInt(-1);
    m_nextQueueIndex = nextQueueIndex >= 0 && nextQueueIndex < m_queue.size()
                           && nextQueueIndex != m_currentIndex
                           ? nextQueueIndex : -1;
    updateShuffleIndices();
    emit queueChanged();
    emit playbackModeChanged();

    // Restore the queue PAUSED: publish the current item's metadata and
    // preload its source, but do not autoplay on startup.
    if (m_currentIndex != -1 && m_currentIndex < m_queue.size()) {
        const QueueItem &item = m_queue[m_currentIndex];
        m_player->setMetadata(item.metadata);
        const QUrl resolved = resolvePlaybackUrl(item);
        if (resolved.isValid())
            m_player->setSource(resolved);
        emit currentItemChanged(itemToMap(item));
    }
}

QUrl QueueManager::resolvePlaybackUrl(const QueueItem &item) const
{
    // 1. A known track row: play the local file when it exists, else the
    //    Jellyfin stream of the mapped item.
    if (item.trackId >= 0 && m_database) {
        if (const auto track = m_database->getTrack(item.trackId)) {
            if (!track->filePath.isEmpty() && QFile::exists(track->filePath)) {
                return QUrl::fromLocalFile(track->filePath);
            }
            if (!track->jellyfinId.isEmpty() && !track->jellyfinServer.isEmpty()) {
                return JellyfinClient::buildStreamUrl(track->jellyfinServer, track->jellyfinId);
            }
        }
    }

    // 2. jellyfin:// marker URLs (streaming rows enqueued from QML).
    if (item.url.scheme() == QLatin1String("jellyfin")) {
        const QString itemId = item.url.host();
        if (m_database) {
            if (const auto track = m_database->getTrackByJellyfinId(itemId)) {
                if (!track->filePath.isEmpty() && QFile::exists(track->filePath)) {
                    return QUrl::fromLocalFile(track->filePath);
                }
                if (!track->jellyfinServer.isEmpty()) {
                    return JellyfinClient::buildStreamUrl(track->jellyfinServer,
                                                          track->jellyfinId);
                }
            }
        }
        return item.url;
    }

    // 3. A demoted row: the local file is gone but the metadata still carries
    //    the Jellyfin identity.
    const QString metadataJellyfinId =
        item.metadata.value(QStringLiteral("jellyfinId")).toString();
    if (!metadataJellyfinId.isEmpty() && m_database) {
        if (const auto track = m_database->getTrackByJellyfinId(metadataJellyfinId)) {
            if (!track->jellyfinServer.isEmpty()) {
                return JellyfinClient::buildStreamUrl(track->jellyfinServer,
                                                      track->jellyfinId);
            }
        }
    }

    // 4. Unknown — today's behavior.
    return item.url;
}

QUrl QueueManager::currentPlaybackUrl() const
{
    if (m_currentIndex < 0 || m_currentIndex >= m_queue.size())
        return QUrl();
    return resolvePlaybackUrl(m_queue[m_currentIndex]);
}

void QueueManager::playCurrent()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_queue.size()) return;

    const QueueItem &item = m_queue[m_currentIndex];
    m_player->setQueueManager(this); // Ensure connection

    // Publish metadata (drives MPRIS + now-playing display)
    m_player->setMetadata(item.metadata);

    // Play the resolved URL (local file, else the Jellyfin stream)
    const QUrl resolved = resolvePlaybackUrl(item);
    if (resolved.isValid()) {
        m_player->setSource(resolved);
        m_player->play();
    }

    emit currentItemChanged(itemToMap(item));
}

int QueueManager::nextIndex() const
{
    if (m_queue.isEmpty()) return -1;
    if (m_nextQueueIndex >= 0 && m_nextQueueIndex < m_queue.size()
        && m_nextQueueIndex != m_currentIndex)
        return m_nextQueueIndex;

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
        struct AlbumBucket {
            QString album;
            QList<int> tracks;
        };
        struct ArtistBucket {
            QString artist;
            QList<AlbumBucket> albums;
        };
        struct SpreadEntry {
            double position;
            int queueIndex;
        };

        auto spreadAndMerge = [](const QList<QList<int>> &sequences) {
            constexpr double ditherRange = 0.2;
            QList<SpreadEntry> entries;
            QRandomGenerator *random = QRandomGenerator::global();
            for (const QList<int> &sequence : sequences) {
                if (sequence.isEmpty())
                    continue;

                const double spacing = 1.0 / sequence.size();
                double position = random->generateDouble() * spacing * (1.0 - ditherRange);
                for (int queueIndex : sequence) {
                    position += spacing
                                + (random->generateDouble() * 2.0 - 1.0)
                                      * spacing * ditherRange;
                    entries.append(SpreadEntry{position, queueIndex});
                }
            }
            std::stable_sort(entries.begin(), entries.end(), [](const SpreadEntry &left,
                                                                const SpreadEntry &right) {
                return left.position < right.position;
            });

            QList<int> merged;
            merged.reserve(entries.size());
            for (const SpreadEntry &entry : entries)
                merged.append(entry.queueIndex);
            return merged;
        };

        QList<int> shuffledIndices;
        shuffledIndices.reserve(m_queue.size());
        for (int i = 0; i < m_queue.size(); ++i)
            shuffledIndices.append(i);
        for (int i = shuffledIndices.size() - 1; i > 0; --i) {
            const int j = QRandomGenerator::global()->bounded(i + 1);
            std::swap(shuffledIndices[i], shuffledIndices[j]);
        }

        if (m_shuffleAlgorithm == ShuffleAlgorithm::Random) {
            m_shuffleIndices = shuffledIndices;
        } else if (m_shuffleAlgorithm == ShuffleAlgorithm::AlbumInterleave) {
            QHash<QString, QList<int>> tracksByAlbum;
            QStringList albumOrder;
            for (int queueIndex : shuffledIndices) {
                const QVariantMap &metadata = m_queue.at(queueIndex).metadata;
                const QString artist = metadata.value("artist").toString().trimmed().toCaseFolded();
                const QString album = metadata.value("album").toString().trimmed().toCaseFolded();
                const QString key = album.isEmpty()
                                        ? QStringLiteral("track:%1").arg(queueIndex)
                                        : artist + QLatin1Char('\x1f') + album;
                if (!tracksByAlbum.contains(key))
                    albumOrder.append(key);
                tracksByAlbum[key].append(queueIndex);
            }

            QString previousAlbum;
            while (m_shuffleIndices.size() < m_queue.size()) {
                QStringList availableAlbums;
                for (const QString &key : albumOrder) {
                    if (!tracksByAlbum.value(key).isEmpty() && key != previousAlbum)
                        availableAlbums.append(key);
                }
                if (availableAlbums.isEmpty()) {
                    for (const QString &key : albumOrder) {
                        if (!tracksByAlbum.value(key).isEmpty())
                            availableAlbums.append(key);
                    }
                }

                const QString selectedAlbum = availableAlbums.at(
                    QRandomGenerator::global()->bounded(availableAlbums.size()));
                QList<int> &tracks = tracksByAlbum[selectedAlbum];
                const int runLimit = qMin(m_albumInterleaveMaxRun, static_cast<int>(tracks.size()));
                const int runLength = 1 + QRandomGenerator::system()->bounded(runLimit);
                for (int i = 0; i < runLength; ++i)
                    m_shuffleIndices.append(tracks.takeFirst());
                previousAlbum = selectedAlbum;
            }
        } else {
            QList<ArtistBucket> artists;
            for (int queueIndex : shuffledIndices) {
                const QVariantMap &metadata = m_queue.at(queueIndex).metadata;
                const QString artist = metadata.value("artist").toString();
                const QString album = metadata.value("album").toString();
                int artistIndex = -1;
                for (int i = 0; i < artists.size(); ++i) {
                    if (artists.at(i).artist == artist) {
                        artistIndex = i;
                        break;
                    }
                }
                if (artistIndex == -1) {
                    artists.append(ArtistBucket{artist, {}});
                    artistIndex = artists.size() - 1;
                }

                QList<AlbumBucket> &albums = artists[artistIndex].albums;
                int albumIndex = -1;
                for (int i = 0; i < albums.size(); ++i) {
                    if (albums.at(i).album == album) {
                        albumIndex = i;
                        break;
                    }
                }
                if (albumIndex == -1) {
                    albums.append(AlbumBucket{album, {}});
                    albumIndex = albums.size() - 1;
                }
                albums[albumIndex].tracks.append(queueIndex);
            }

            QList<QList<int>> artistSequences;
            artistSequences.reserve(artists.size());
            for (const ArtistBucket &artist : artists) {
                QList<QList<int>> albumSequences;
                albumSequences.reserve(artist.albums.size());
                for (const AlbumBucket &album : artist.albums)
                    albumSequences.append(album.tracks);
                artistSequences.append(spreadAndMerge(albumSequences));
            }
            m_shuffleIndices = spreadAndMerge(artistSequences);
        }
    }
    if (m_shuffle && gistShuffleEnabled())
        updateGistShuffleIndices();
    m_shufflePosition = m_shuffle ? m_shuffleIndices.indexOf(m_currentIndex) : -1;
}

void QueueManager::updateGistShuffleIndices()
{
    QList<int> analyzedIndices;
    QHash<int, QVector<double>> normalizedFeatures;
    for (int i = 0; i < m_queue.size(); ++i) {
        const QUrl &url = m_queue.at(i).url;
        if (hasGistFeatures(url))
            analyzedIndices.append(i);
    }
    if (analyzedIndices.size() < 2)
        return;

    constexpr int featureCount = GistAudioAnalyzer::FeatureCount;
    QVector<double> means(featureCount, 0.0);
    QVector<double> scales(featureCount, 0.0);
    for (int index : analyzedIndices) {
        const QVector<double> &features = m_gistFeatures.value(gistCacheKey(m_queue.at(index).url));
        for (int feature = 0; feature < featureCount; ++feature)
            means[feature] += features.at(feature);
    }
    for (double &mean : means)
        mean /= analyzedIndices.size();

    for (int index : analyzedIndices) {
        const QVector<double> &features = m_gistFeatures.value(gistCacheKey(m_queue.at(index).url));
        for (int feature = 0; feature < featureCount; ++feature) {
            const double delta = features.at(feature) - means.at(feature);
            scales[feature] += delta * delta;
        }
    }
    for (double &scale : scales) {
        scale = std::sqrt(scale / analyzedIndices.size());
        if (scale < 1e-9)
            scale = 1.0;
    }
    for (int index : analyzedIndices) {
        const QVector<double> &features = m_gistFeatures.value(gistCacheKey(m_queue.at(index).url));
        QVector<double> normalized(featureCount);
        for (int feature = 0; feature < featureCount; ++feature)
            normalized[feature] = (features.at(feature) - means.at(feature)) / scales.at(feature);
        normalizedFeatures.insert(index, normalized);
    }

    QList<int> remaining = analyzedIndices;
    QList<int> gistOrder;
    const int first = QRandomGenerator::global()->bounded(remaining.size());
    int current = remaining.takeAt(first);
    gistOrder.append(current);
    while (!remaining.isEmpty()) {
        const QVector<double> &previous = normalizedFeatures.value(current);
        QList<QPair<double, int>> candidates;
        candidates.reserve(remaining.size());
        for (int candidate : remaining) {
            const QVector<double> &next = normalizedFeatures.value(candidate);
            double distance = 0.0;
            for (int feature = 0; feature < featureCount; ++feature) {
                const double delta = previous.at(feature) - next.at(feature);
                distance += delta * delta;
            }
            candidates.append(qMakePair(distance, candidate));
        }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const auto &left, const auto &right) {
                             return left.first < right.first;
                         });
        const int candidateCount = std::min(3, static_cast<int>(candidates.size()));
        const int selected = QRandomGenerator::global()->bounded(candidateCount);
        current = candidates.at(selected).second;
        remaining.removeOne(current);
        gistOrder.append(current);
    }

    QSet<int> analyzedSet;
    for (int index : analyzedIndices)
        analyzedSet.insert(index);
    int gistPosition = 0;
    for (int &queueIndex : m_shuffleIndices) {
        if (analyzedSet.contains(queueIndex))
            queueIndex = gistOrder.at(gistPosition++);
    }
}

void QueueManager::analyzeQueueTracks()
{
    if (!m_shuffle || !gistShuffleEnabled())
        return;

    QList<QUrl> urlsToAnalyze;
    for (const QueueItem &item : m_queue) {
        if (item.url.isLocalFile() && !hasGistFeatures(item.url))
            urlsToAnalyze.append(item.url);
    }
    for (const QUrl &url : urlsToAnalyze)
        m_gistAudioAnalyzer->enqueue(url);
    setGistScanInProgress(m_gistAudioAnalyzer->isBusy());
}

void QueueManager::onGistFeaturesReady(const QUrl &url, const QVector<double> &features, qint64 sourceMtime)
{
    if (features.size() != GistAudioAnalyzer::FeatureCount)
        return;

    const QString key = gistCacheKey(url);
    m_gistFeatures.insert(key, features);
    m_gistFeatureMtimes.insert(key, sourceMtime);
    if (m_database) {
        QVariantList values;
        values.reserve(features.size());
        for (double feature : features)
            values.append(feature);
        m_database->saveGistAudioFeatures(key, sourceMtime, values);
    }
}

void QueueManager::onGistTrackFinished(const QUrl &url, bool success)
{
    Q_UNUSED(success);
    if (!m_fullLibraryScanSources.remove(gistCacheKey(url)))
        return;
    m_gistScanCompleted = qMin(m_gistScanCompleted + 1, m_gistScanTotal);
    emit gistScanProgressChanged();
}

void QueueManager::setGistScanInProgress(bool inProgress)
{
    if (m_gistScanInProgress == inProgress)
        return;
    m_gistScanInProgress = inProgress;
    emit gistScanProgressChanged();
}

bool QueueManager::hasGistFeatures(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;

    const QFileInfo file(url.toLocalFile());
    if (!file.isFile())
        return false;

    const QString key = file.absoluteFilePath();
    const qint64 mtime = file.lastModified().toMSecsSinceEpoch();
    if (m_gistFeatureMtimes.value(key, -1) == mtime)
        return m_gistFeatures.contains(key);

    m_gistFeatureMtimes.insert(key, mtime);
    m_gistFeatures.remove(key);
    if (!m_database)
        return false;

    const QVariantList stored = m_database->getGistAudioFeatures(file.absoluteFilePath(), mtime);
    if (stored.size() != GistAudioAnalyzer::FeatureCount)
        return false;

    QVector<double> features;
    features.reserve(stored.size());
    for (const QVariant &value : stored) {
        bool ok = false;
        const double feature = value.toDouble(&ok);
        if (!ok || !std::isfinite(feature))
            return false;
        features.append(feature);
    }
    m_gistFeatures.insert(key, features);
    return true;
}

QVariantMap QueueManager::itemToMap(const QueueItem &item) const
{
    QVariantMap map = item.metadata;
    map["url"] = item.url.toString();
    map["trackId"] = item.trackId;
    return map;
}