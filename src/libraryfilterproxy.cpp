// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "libraryfilterproxy.h"

#include "playlistmodel.h"

#include <QChar>

LibraryFilterProxyModel::LibraryFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);

    m_searchDebounce.setSingleShot(true);
    m_searchDebounce.setInterval(150);
    connect(&m_searchDebounce, &QTimer::timeout, this, [this]() {
        if (m_pendingSearchText == m_searchText) {
            return;
        }
        m_searchText = m_pendingSearchText;
        Q_EMIT searchTextChanged();
        invalidateFilter();
    });
    connect(this, &QAbstractItemModel::rowsInserted, this, &LibraryFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &LibraryFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &LibraryFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &LibraryFilterProxyModel::countChanged);
}

bool LibraryFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    Q_UNUSED(sourceParent)
    if (!m_artistFilter.isEmpty()
        && sourceString(sourceRow, PlaylistModel::ArtistRole) != m_artistFilter) {
        return false;
    }
    if (!m_albumFilter.isEmpty()
        && sourceString(sourceRow, PlaylistModel::AlbumRole) != m_albumFilter) {
        return false;
    }
    if (m_searchText.isEmpty()) {
        return true;
    }
    return sourceString(sourceRow, PlaylistModel::TitleRole).contains(m_searchText, Qt::CaseInsensitive)
        || sourceString(sourceRow, PlaylistModel::ArtistRole).contains(m_searchText, Qt::CaseInsensitive)
        || sourceString(sourceRow, PlaylistModel::AlbumRole).contains(m_searchText, Qt::CaseInsensitive);
}

bool LibraryFilterProxyModel::lessThan(const QModelIndex &sourceLeft, const QModelIndex &sourceRight) const
{
    switch (m_sortMode) {
    case SortMode::LibraryOrder:
        return sourceLeft.row() < sourceRight.row();
    case SortMode::Duration:
        return sourceLeft.data(PlaylistModel::DurationRole).toLongLong()
            < sourceRight.data(PlaylistModel::DurationRole).toLongLong();
    case SortMode::Title:
        return m_collator.compare(sourceLeft.data(PlaylistModel::TitleRole).toString(),
                                  sourceRight.data(PlaylistModel::TitleRole).toString()) < 0;
    case SortMode::Artist:
        return m_collator.compare(sourceLeft.data(PlaylistModel::ArtistRole).toString(),
                                  sourceRight.data(PlaylistModel::ArtistRole).toString()) < 0;
    case SortMode::Album:
        return m_collator.compare(sourceLeft.data(PlaylistModel::AlbumRole).toString(),
                                  sourceRight.data(PlaylistModel::AlbumRole).toString()) < 0;
    }
    return sourceLeft.row() < sourceRight.row();
}

QHash<int, QByteArray> LibraryFilterProxyModel::roleNames() const
{
    QHash<int, QByteArray> roles = QSortFilterProxyModel::roleNames();
    roles.insert(SectionRole, "section");
    return roles;
}

QVariant LibraryFilterProxyModel::data(const QModelIndex &index, int role) const
{
    if (role != SectionRole) {
        return QSortFilterProxyModel::data(index, role);
    }
    const int row = mapToSource(index).row();
    switch (m_sortMode) {
    case SortMode::Title: {
        const QString title = sourceString(row, PlaylistModel::TitleRole);
        if (title.isEmpty()) {
            return QStringLiteral("#");
        }
        const QChar first = title.at(0).toUpper();
        return first.isLetter() ? QVariant(first) : QVariant(QStringLiteral("#"));
    }
    case SortMode::Artist:
        return sourceString(row, PlaylistModel::ArtistRole);
    case SortMode::Album:
        return sourceString(row, PlaylistModel::AlbumRole);
    case SortMode::LibraryOrder:
    case SortMode::Duration:
        break;
    }
    return QVariant();
}

QString LibraryFilterProxyModel::sourceString(int sourceRow, PlaylistModel::Roles role) const
{
    if (!sourceModel()) {
        return QString();
    }
    return sourceModel()
        ->index(sourceRow, 0)
        .data(role)
        .toString();
}

QString LibraryFilterProxyModel::searchText() const
{
    return m_searchText;
}

void LibraryFilterProxyModel::setSearchText(const QString &searchText)
{
    if (m_pendingSearchText == searchText) {
        return;
    }
    m_pendingSearchText = searchText;
    if (searchText.isEmpty()) {
        m_searchDebounce.stop();
        if (m_searchText.isEmpty()) {
            return;
        }
        m_searchText.clear();
        Q_EMIT searchTextChanged();
        invalidateFilter();
        return;
    }
    m_searchDebounce.start();
}

QString LibraryFilterProxyModel::artistFilter() const
{
    return m_artistFilter;
}

void LibraryFilterProxyModel::setArtistFilter(const QString &artistFilter)
{
    if (m_artistFilter == artistFilter) {
        return;
    }
    m_artistFilter = artistFilter;
    Q_EMIT artistFilterChanged();
    invalidateFilter();
}

QString LibraryFilterProxyModel::albumFilter() const
{
    return m_albumFilter;
}

void LibraryFilterProxyModel::setAlbumFilter(const QString &albumFilter)
{
    if (m_albumFilter == albumFilter) {
        return;
    }
    m_albumFilter = albumFilter;
    Q_EMIT albumFilterChanged();
    invalidateFilter();
}

LibraryFilterProxyModel::SortMode LibraryFilterProxyModel::sortMode() const
{
    return m_sortMode;
}

void LibraryFilterProxyModel::setSortMode(SortMode sortMode)
{
    if (m_sortMode == sortMode) {
        return;
    }
    m_sortMode = sortMode;
    Q_EMIT sortModeChanged();
    invalidate();
}

bool LibraryFilterProxyModel::sectionsEnabled() const
{
    return m_sortMode == SortMode::Title || m_sortMode == SortMode::Artist
        || m_sortMode == SortMode::Album;
}

int LibraryFilterProxyModel::count() const
{
    return rowCount();
}

int LibraryFilterProxyModel::mapToSourceRow(int proxyRow) const
{
    return mapToSource(index(proxyRow, 0)).row();
}

#include "moc_libraryfilterproxy.cpp"
