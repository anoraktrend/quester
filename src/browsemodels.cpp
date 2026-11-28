// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "browsemodels.h"

#include "playlistmodel.h"

#include <QCollator>

namespace {

QCollator makeCollator()
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    return collator;
}

} // namespace

// ------------------------------------------------------------------ Artists

ArtistsModel::ArtistsModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(2000);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &ArtistsModel::rebuild);
}

int ArtistsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QVariant ArtistsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, QAbstractItemModel::CheckIndexOption::ParentIsInvalid
                                 | QAbstractItemModel::CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case NameRole:
        return entry.name;
    case TrackCountRole:
        return entry.trackCount;
    case AlbumCountRole:
        return entry.albumCount;
    case CoverUrlRole:
        return entry.coverUrl;
    case Qt::DisplayRole:
        return entry.name;
    }
    return {};
}

QHash<int, QByteArray> ArtistsModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {TrackCountRole, "trackCount"},
        {AlbumCountRole, "albumCount"},
        {CoverUrlRole, "coverUrl"},
        {Qt::DisplayRole, "display"},
    };
}

QAbstractItemModel *ArtistsModel::sourceModel() const
{
    return m_sourceModel;
}

void ArtistsModel::setSourceModel(QAbstractItemModel *sourceModel)
{
    if (m_sourceModel == sourceModel) {
        return;
    }
    if (m_sourceModel) {
        disconnect(m_sourceModel, nullptr, this, nullptr);
    }
    m_sourceModel = sourceModel;
    if (m_sourceModel) {
        connect(m_sourceModel, &QAbstractItemModel::rowsInserted, this, &ArtistsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::rowsRemoved, this, &ArtistsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::modelReset, this, &ArtistsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::dataChanged, this, &ArtistsModel::scheduleRebuild);
    }
    Q_EMIT sourceModelChanged();
    scheduleRebuild();
}

void ArtistsModel::scheduleRebuild()
{
    m_rebuildTimer.start();
}

void ArtistsModel::rebuild()
{
    if (!m_sourceModel) {
        return;
    }
    QCollator collator = makeCollator();
    QHash<QString, Entry> byName;
    const int rows = m_sourceModel->rowCount();
    byName.reserve(rows / 8);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex idx = m_sourceModel->index(row, 0);
        const QString artist = idx.data(PlaylistModel::ArtistRole).toString();
        const QString album = idx.data(PlaylistModel::AlbumRole).toString();
        const QUrl cover = idx.data(PlaylistModel::CoverUrlRole).toUrl();
        Entry &entry = byName[artist];
        entry.name = artist;
        ++entry.trackCount;
        // Album counts per artist: track the distinct albums seen via a
        // per-entry set that lives alongside the hash value.
        if (cover.isValid() && entry.coverUrl.isEmpty()) {
            entry.coverUrl = cover;
        }
        if (!entry.albumSet.contains(album)) {
            entry.albumSet.insert(album);
            ++entry.albumCount;
        }
    }

    QVector<Entry> entries;
    entries.reserve(byName.size());
    for (const Entry &entry : std::as_const(byName)) {
        entries << entry;
    }
    std::sort(entries.begin(), entries.end(),
              [&collator](const Entry &a, const Entry &b) {
                  return collator.compare(a.name, b.name) < 0;
              });

    beginResetModel();
    m_entries = entries;
    endResetModel();
}

// ------------------------------------------------------------------- Albums

AlbumsModel::AlbumsModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(2000);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &AlbumsModel::rebuild);
}

int AlbumsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QVariant AlbumsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, QAbstractItemModel::CheckIndexOption::ParentIsInvalid
                                 | QAbstractItemModel::CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case NameRole:
        return entry.name;
    case ArtistRole:
        return entry.artist;
    case TrackCountRole:
        return entry.trackCount;
    case CoverUrlRole:
        return entry.coverUrl;
    case Qt::DisplayRole:
        return entry.name;
    }
    return {};
}

QHash<int, QByteArray> AlbumsModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {ArtistRole, "artist"},
        {TrackCountRole, "trackCount"},
        {CoverUrlRole, "coverUrl"},
        {Qt::DisplayRole, "display"},
    };
}

QAbstractItemModel *AlbumsModel::sourceModel() const
{
    return m_sourceModel;
}

void AlbumsModel::setSourceModel(QAbstractItemModel *sourceModel)
{
    if (m_sourceModel == sourceModel) {
        return;
    }
    if (m_sourceModel) {
        disconnect(m_sourceModel, nullptr, this, nullptr);
    }
    m_sourceModel = sourceModel;
    if (m_sourceModel) {
        connect(m_sourceModel, &QAbstractItemModel::rowsInserted, this, &AlbumsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::rowsRemoved, this, &AlbumsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::modelReset, this, &AlbumsModel::scheduleRebuild);
        connect(m_sourceModel, &QAbstractItemModel::dataChanged, this, &AlbumsModel::scheduleRebuild);
    }
    Q_EMIT sourceModelChanged();
    scheduleRebuild();
}

QString AlbumsModel::artist() const
{
    return m_artist;
}

void AlbumsModel::setArtist(const QString &artist)
{
    if (m_artist == artist) {
        return;
    }
    m_artist = artist;
    Q_EMIT artistChanged();
    rebuild();
}

void AlbumsModel::scheduleRebuild()
{
    m_rebuildTimer.start();
}

void AlbumsModel::rebuild()
{
    if (!m_sourceModel) {
        return;
    }
    QCollator collator = makeCollator();
    QHash<QString, Entry> byKey;
    const int rows = m_sourceModel->rowCount();
    byKey.reserve(rows / 8);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex idx = m_sourceModel->index(row, 0);
        const QString album = idx.data(PlaylistModel::AlbumRole).toString();
        const QString artist = idx.data(PlaylistModel::ArtistRole).toString();
        if (!m_artist.isEmpty() && artist != m_artist) {
            continue;
        }
        const QUrl cover = idx.data(PlaylistModel::CoverUrlRole).toUrl();
        // Key albums by (artist, album) so same-named albums by different
        // artists stay separate cards.
        const QString key = artist + QLatin1Char('\x1F') + album;
        Entry &entry = byKey[key];
        entry.name = album;
        entry.artist = artist;
        ++entry.trackCount;
        if (cover.isValid() && entry.coverUrl.isEmpty()) {
            entry.coverUrl = cover;
        }
    }

    QVector<Entry> entries;
    entries.reserve(byKey.size());
    for (const Entry &entry : std::as_const(byKey)) {
        entries << entry;
    }
    std::sort(entries.begin(), entries.end(),
              [&collator](const Entry &a, const Entry &b) {
                  const int byArtist = collator.compare(a.artist, b.artist);
                  return byArtist != 0 ? byArtist < 0 : collator.compare(a.name, b.name) < 0;
              });

    beginResetModel();
    m_entries = entries;
    endResetModel();
}

#include "moc_browsemodels.cpp"
