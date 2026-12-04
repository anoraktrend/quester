#include "qqueuemodel.h"
#include "queuemanager.h"
#include <QDebug>

QQueueModel::QQueueModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_queueManager(nullptr)
{
}

QQueueModel::QQueueModel(QueueManager *queueManager, QObject *parent)
    : QAbstractListModel(parent)
    , m_queueManager(queueManager)
{
    connect(m_queueManager, &QueueManager::queueChanged, this, &QQueueModel::onQueueChanged);
    connect(m_queueManager, &QueueManager::currentIndexChanged, this, &QQueueModel::onCurrentIndexChanged);
}

int QQueueModel::firstIndexOfSection(const QString &album) const
{
    const QVariantList queue = m_queueManager->queue();
    for (int i = 0; i < queue.size(); ++i) {
        if (queue.at(i).toMap().value("album").toString() == album)
            return i;
    }
    return -1;
}

int QQueueModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_queueManager->count();
}

QVariant QQueueModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    QVariantMap item = m_queueManager->queue().value(index.row()).toMap();
    int currentIdx = m_queueManager->currentIndex();

    switch (role) {
    case UrlRole:
        return item.value("url");
    case TitleRole:
        return item.value("title");
    case ArtistRole:
        return item.value("artist");
    case AlbumRole:
        return item.value("album");
    case DurationRole:
        return item.value("duration");
    case CoverArtPathRole:
        return item.value("coverArtPath");
    case TrackIdRole:
        return item.value("trackId");
    case IsCurrentRole:
        return index.row() == currentIdx;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> QQueueModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[UrlRole] = "url";
    roles[TitleRole] = "title";
    roles[ArtistRole] = "artist";
    roles[AlbumRole] = "album";
    roles[DurationRole] = "duration";
    roles[CoverArtPathRole] = "coverArtPath";
    roles[TrackIdRole] = "trackId";
    roles[IsCurrentRole] = "isCurrent";
    return roles;
}

int QQueueModel::currentIndex() const
{
    return m_queueManager->currentIndex();
}

QVariantMap QQueueModel::get(int row) const
{
    if (row < 0 || row >= rowCount()) return {};

    QVariantMap item = m_queueManager->queue().value(row).toMap();
    item["isCurrent"] = (row == m_queueManager->currentIndex());
    if (!item.contains("album"))
        item["album"] = QString();
    if (!item.contains("artist"))
        item["artist"] = QString();
    if (!item.contains("coverArtPath"))
        item["coverArtPath"] = QString();
    return item;
}

void QQueueModel::onQueueChanged()
{
    qDebug() << "QQueueModel::onQueueChanged rowCount:" << m_queueManager->count();
    beginResetModel();
    endResetModel();
    emit countChanged();
}

void QQueueModel::onCurrentIndexChanged()
{
    emit currentIndexChanged();
    // Update isCurrent role for affected rows
    int oldCurrent = -1; // We don't track old value easily
    int newCurrent = m_queueManager->currentIndex();

    // Emit dataChanged for the two affected rows
    if (oldCurrent >= 0 && oldCurrent < rowCount()) {
        emit dataChanged(index(oldCurrent), index(oldCurrent), {IsCurrentRole});
    }
    if (newCurrent >= 0 && newCurrent < rowCount()) {
        emit dataChanged(index(newCurrent), index(newCurrent), {IsCurrentRole});
    }
}