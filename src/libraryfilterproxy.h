// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QCollator>
#include <QSortFilterProxyModel>
#include <QQmlEngine>
#include <QTimer>

#include "playlistmodel.h"

//! Proxy between the playlist model and the library list view: free-text
//! search over title/artist/album, exact artist/album filters (drill-down
//! pages), sort modes, and a computed "section" role for the list headers.
class LibraryFilterProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT

    //! Free-text search over title, artist, and album (debounced).
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    //! Exact artist match (drill-down); empty disables it.
    Q_PROPERTY(QString artistFilter READ artistFilter WRITE setArtistFilter NOTIFY artistFilterChanged)
    //! Exact album match (drill-down); empty disables it.
    Q_PROPERTY(QString albumFilter READ albumFilter WRITE setAlbumFilter NOTIFY albumFilterChanged)
    Q_PROPERTY(SortMode sortMode READ sortMode WRITE setSortMode NOTIFY sortModeChanged)
    //! True when the current sort mode produces section headers.
    Q_PROPERTY(bool sectionsEnabled READ sectionsEnabled NOTIFY sortModeChanged)
    //! Number of rows passing the filters.
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum SortMode { LibraryOrder, Title, Artist, Album, Duration };
    Q_ENUM(SortMode)

    explicit LibraryFilterProxyModel(QObject *parent = nullptr);

    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
    bool lessThan(const QModelIndex &sourceLeft, const QModelIndex &sourceRight) const override;
    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    QString searchText() const;
    void setSearchText(const QString &searchText);
    QString artistFilter() const;
    void setArtistFilter(const QString &artistFilter);
    QString albumFilter() const;
    void setAlbumFilter(const QString &albumFilter);
    SortMode sortMode() const;
    void setSortMode(SortMode sortMode);
    bool sectionsEnabled() const;
    int count() const;

    //! Source-model row for a proxy row (the engine plays source rows).
    Q_INVOKABLE int mapToSourceRow(int proxyRow) const;

Q_SIGNALS:
    void searchTextChanged();
    void artistFilterChanged();
    void albumFilterChanged();
    void sortModeChanged();
    void countChanged();

private:
    QString sourceString(int sourceRow, PlaylistModel::Roles role) const;

    QString m_searchText;
    QString m_pendingSearchText;
    QString m_artistFilter;
    QString m_albumFilter;
    SortMode m_sortMode = SortMode::LibraryOrder;
    QCollator m_collator;
    QTimer m_searchDebounce;

    static constexpr int SectionRole = Qt::UserRole + 200;
};
