#include "qalbummodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>
#include <QStringList>

QAlbumModel::QAlbumModel(QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(nullptr)
{
}

QAlbumModel::QAlbumModel(LibraryDatabase *database, QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(database)
{
    m_baseQuery = R"(
        SELECT
            album,
            artist,
            album_artist,
            year,
            track_count,
            total_duration,
            cover_art_path,
            musicbrainz_albumid,
            musicbrainz_albumartistid,
            file_path,
            track_id
        FROM albums
    )";

    // Auto-refresh when database changes
    if (m_database) {
        connect(m_database, &LibraryDatabase::trackAdded, this, &QAlbumModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackUpdated, this, &QAlbumModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackRemoved, this, &QAlbumModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::libraryChanged, this, &QAlbumModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::jellyfinVisibilityChanged, this, &QAlbumModel::refresh, Qt::QueuedConnection);
    }

    refresh();
}

void QAlbumModel::setQuery(const QString &query)
{
    QString fullQuery = m_baseQuery;
    if (!query.isEmpty()) {
        fullQuery += " WHERE " + query;
    }
    fullQuery += " ORDER BY artist, year, album";
    qDebug() << "QAlbumModel::setQuery - fullQuery:" << fullQuery;
    
    if (!m_database) {
        qCritical() << "QAlbumModel::setQuery - no database connection!";
        return;
    }
    
    QSqlDatabase db = m_database->database();
    if (!db.isOpen()) {
        qCritical() << "QAlbumModel::setQuery - database not open!";
        return;
    }
    
    // Test query first to catch errors
    QSqlQuery testQuery(db);
    if (!testQuery.exec(fullQuery)) {
        qCritical() << "QAlbumModel::setQuery - query failed:" << testQuery.lastError().text();
        return;
    }
    
    QSqlQueryModel::setQuery(fullQuery, db);
    
    qDebug() << "QAlbumModel::setQuery - rowCount:" << rowCount();
    emit countChanged();
}

void QAlbumModel::setSearchQuery(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (m_searchFilter == trimmed)
        return;
    m_searchFilter = trimmed;
    applyFilters();
}

// Combines the artist drilldown filter with the "Filter current view" text
void QAlbumModel::applyFilters()
{
    QStringList clauses;
    if (!m_artistFilter.isEmpty()) {
        QString escaped = m_artistFilter;
        escaped.replace("'", "''");
        clauses << QString("artist = '%1'").arg(escaped);
    }
    if (!m_searchFilter.isEmpty()) {
        QString escaped = m_searchFilter;
        escaped.replace("'", "''");
        clauses << QString("(album LIKE '%%%1%' OR artist LIKE '%%%1%' OR album_artist LIKE '%%%1%')").arg(escaped);
    }
    // Jellyfin-only albums hide while no Jellyfin session is active.
    if (m_database && !m_database->jellyfinVisible()) {
        clauses << QStringLiteral("NOT jellyfin_only");
    }
    setQuery(clauses.isEmpty() ? QString() : clauses.join(" AND "));
}

void QAlbumModel::setArtistFilter(const QString &artist)
{
    const QString trimmed = artist.trimmed();
    if (m_artistFilter == trimmed)
        return;
    m_artistFilter = trimmed;
    applyFilters();
}

void QAlbumModel::refresh()
{
    // Re-apply any active filters after a library rescan
    applyFilters();
}

QHash<int, QByteArray> QAlbumModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[ArtistRole] = "artist";
    roles[AlbumArtistRole] = "albumArtist";
    roles[YearRole] = "year";
    roles[TrackCountRole] = "trackCount";
    roles[TotalDurationRole] = "totalDuration";
    roles[CoverArtPathRole] = "coverArtPath";
    roles[MusicBrainzAlbumIdRole] = "musicBrainzAlbumId";
    roles[MusicBrainzAlbumArtistIdRole] = "musicBrainzAlbumArtistId";
    roles[FilePathRole] = "filePath";
    roles[TrackIdRole] = "trackId";
    return roles;
}

QVariant QAlbumModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    // For Qt::DisplayRole and Qt::EditRole, use base implementation
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return QSqlQueryModel::data(index, role);
    }

    // For custom roles, map roles to column names and get data without calling record()
    static QHash<int, QString> roleToColumn = {
        {NameRole, "album"},
        {ArtistRole, "artist"},
        {AlbumArtistRole, "album_artist"},
        {YearRole, "year"},
        {TrackCountRole, "track_count"},
        {TotalDurationRole, "total_duration"},
        {CoverArtPathRole, "cover_art_path"},
        {MusicBrainzAlbumIdRole, "musicbrainz_albumid"},
        {MusicBrainzAlbumArtistIdRole, "musicbrainz_albumartistid"},
        {FilePathRole, "file_path"},
        {TrackIdRole, "track_id"}
    };

    auto it = roleToColumn.find(role);
    if (it != roleToColumn.end()) {
        int column = columnIndexForName(*it);
        if (column >= 0) {
            QModelIndex columnIndex = index.siblingAtColumn(column);
            return QSqlQueryModel::data(columnIndex, Qt::DisplayRole);
        }
    }

    return QSqlQueryModel::data(index, role);
}

int QAlbumModel::columnIndexForName(const QString &name) const
{
    QSqlRecord record = QSqlQueryModel::record(0);
    for (int i = 0; i < record.count(); ++i) {
        if (record.fieldName(i) == name) {
            return i;
        }
    }
    return -1;
}

QVariantMap QAlbumModel::get(int row) const
{
    QVariantMap map;
    if (row < 0 || row >= rowCount()) return map;

    QSqlRecord record = QSqlQueryModel::record(row);
    if (record.isEmpty()) return map;

    QHash<int, QByteArray> roles = roleNames();
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it) {
        map[QString::fromUtf8(it.value())] = record.value(it.key());
    }

    return map;
}

