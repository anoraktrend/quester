#include "qtrackmodel.h"
#include "librarydatabase.h"
#include <QUrl>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QDebug>

QTrackModel::QTrackModel(QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(nullptr)
{
}

QTrackModel::QTrackModel(LibraryDatabase *database, QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(database)
{
    m_baseQuery = R"(
        SELECT
            id, file_path, title, artist, album, duration,
            track_number, disc_number, year,
            album_artist, composer, genre, bpm,
            cover_art_path,
            musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
            play_count, last_played, rating,
            jellyfin_id
        FROM tracks
    )";

    // Auto-refresh when database changes
    if (m_database) {
        connect(m_database, &LibraryDatabase::trackAdded, this, &QTrackModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackUpdated, this, &QTrackModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackRemoved, this, &QTrackModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::libraryChanged, this, &QTrackModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::jellyfinVisibilityChanged, this, &QTrackModel::refresh, Qt::QueuedConnection);
    }

    refresh();
}

void QTrackModel::setQuery(const QString &query)
{
    QString fullQuery = m_baseQuery;
    if (!query.isEmpty()) {
        fullQuery += " WHERE " + query;
    }
    // Streaming rows hide while no Jellyfin session is active.
    if (m_database && !m_database->jellyfinVisible()) {
        fullQuery += query.isEmpty() ? " WHERE file_path IS NOT NULL"
                                     : " AND file_path IS NOT NULL";
    }
    fullQuery += " ORDER BY artist, album, disc_number, track_number, title COLLATE NOCASE";
    qDebug() << "QTrackModel::setQuery - fullQuery:" << fullQuery;
    
    if (!m_database) {
        qCritical() << "QTrackModel::setQuery - no database connection!";
        return;
    }
    
    QSqlDatabase db = m_database->database();
    if (!db.isOpen()) {
        qCritical() << "QTrackModel::setQuery - database not open!";
        return;
    }
    
    // Test query first to catch errors
    QSqlQuery testQuery(db);
    if (!testQuery.exec(fullQuery)) {
        qCritical() << "QTrackModel::setQuery - query failed:" << testQuery.lastError().text();
        return;
    }
    
    QSqlQueryModel::setQuery(fullQuery, db);
    
    qDebug() << "QTrackModel::setQuery - rowCount:" << rowCount();
    emit countChanged();
    emit filterChanged(fullQuery);
}

void QTrackModel::setFilter(const QString &filter)
{
    setQuery(filter);
}

void QTrackModel::setArtistFilter(const QString &artist)
{
    if (artist.isEmpty()) {
        setQuery("");
    } else {
        QString escaped = artist;
        escaped.replace("'", "''");
        setQuery(QString("artist = '%1'").arg(escaped));
    }
}

void QTrackModel::setAlbumFilter(const QString &album,
                                 const QString &artist,
                                 const QString &musicBrainzAlbumId,
                                 int year)
{
    if (album.isEmpty()) {
        setQuery("");
        return;
    }

    QString escapedAlbum = album;
    escapedAlbum.replace("'", "''");
    QString filter = QString("album = '%1'").arg(escapedAlbum);
    if (!artist.isEmpty()) {
        QString escapedArtist = artist;
        escapedArtist.replace("'", "''");
        filter += QString(" AND artist = '%1'").arg(escapedArtist);
    }
    if (!musicBrainzAlbumId.isEmpty()) {
        QString escapedAlbumId = musicBrainzAlbumId;
        escapedAlbumId.replace("'", "''");
        filter += QString(" AND musicbrainz_albumid = '%1'").arg(escapedAlbumId);
    }
    if (year >= 0)
        filter += QString(" AND year = %1").arg(year);
    qDebug() << "QTrackModel::setAlbumFilter - album:" << album << "artist:" << artist << "filter:" << filter;
    setQuery(filter);
}

void QTrackModel::setSearchQuery(const QString &query)
{
    if (query.isEmpty()) {
        setQuery("");
        return;
    }

    QString escaped = query;
    escaped.replace("'", "''");
    QString filter = QString(
        "title LIKE '%%1%' OR artist LIKE '%%1%' OR album LIKE '%%1%' OR album_artist LIKE '%%1%'"
    ).arg(escaped);
    setQuery(filter);
}

void QTrackModel::refresh()
{
    setQuery("");
}

QHash<int, QByteArray> QTrackModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[IdRole] = "trackId";
    roles[FilePathRole] = "filePath";
    roles[TitleRole] = "title";
    roles[ArtistRole] = "artist";
    roles[AlbumRole] = "album";
    roles[DurationRole] = "duration";
    roles[TrackNumberRole] = "trackNumber";
    roles[DiscNumberRole] = "discNumber";
    roles[YearRole] = "year";
    roles[AlbumArtistRole] = "albumArtist";
    roles[ComposerRole] = "composer";
    roles[GenreRole] = "genre";
    roles[BpmRole] = "bpm";
    roles[CoverArtPathRole] = "coverArtPath";
    roles[MusicBrainzTrackIdRole] = "musicBrainzTrackId";
    roles[MusicBrainzArtistIdRole] = "musicBrainzArtistId";
    roles[MusicBrainzAlbumIdRole] = "musicBrainzAlbumId";
    roles[PlayCountRole] = "playCount";
    roles[LastPlayedRole] = "lastPlayed";
    roles[RatingRole] = "rating";
    roles[JellyfinIdRole] = "jellyfinId";
    roles[PlaybackUrlRole] = "playbackUrl";
    return roles;
}

QVariant QTrackModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    // For Qt::DisplayRole and Qt::EditRole, use base implementation
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return QSqlQueryModel::data(index, role);
    }

    // For custom roles, map roles to column names
    static QHash<int, QString> roleToColumn = {
        {IdRole, "id"},
        {FilePathRole, "file_path"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {AlbumRole, "album"},
        {DurationRole, "duration"},
        {TrackNumberRole, "track_number"},
        {DiscNumberRole, "disc_number"},
        {YearRole, "year"},
        {AlbumArtistRole, "album_artist"},
        {ComposerRole, "composer"},
        {GenreRole, "genre"},
        {BpmRole, "bpm"},
        {CoverArtPathRole, "cover_art_path"},
        {MusicBrainzTrackIdRole, "musicbrainz_trackid"},
        {MusicBrainzArtistIdRole, "musicbrainz_artistid"},
        {MusicBrainzAlbumIdRole, "musicbrainz_albumid"},
        {PlayCountRole, "play_count"},
        {LastPlayedRole, "last_played"},
        {RatingRole, "rating"},
        {JellyfinIdRole, "jellyfin_id"}
    };

    if (role == PlaybackUrlRole) {
        // The local file when present, otherwise the Jellyfin stream marker
        // QueueManager resolves at play time.
        const int filePathColumn = columnIndexForName(QStringLiteral("file_path"));
        const int jellyfinIdColumn = columnIndexForName(QStringLiteral("jellyfin_id"));
        if (filePathColumn < 0 || jellyfinIdColumn < 0) {
            return QVariant();
        }
        const QString filePath = QSqlQueryModel::data(index.siblingAtColumn(filePathColumn),
                                                      Qt::DisplayRole).toString();
        if (!filePath.isEmpty()) {
            return QUrl::fromLocalFile(filePath).toString();
        }
        const QString jellyfinId = QSqlQueryModel::data(index.siblingAtColumn(jellyfinIdColumn),
                                                        Qt::DisplayRole).toString();
        return jellyfinId.isEmpty() ? QVariant() : QStringLiteral("jellyfin://") + jellyfinId;
    }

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

int QTrackModel::columnIndexForName(const QString &name) const
{
    QSqlRecord record = QSqlQueryModel::record(0);
    for (int i = 0; i < record.count(); ++i) {
        if (record.fieldName(i) == name) {
            return i;
        }
    }
    return -1;
}

QVariantMap QTrackModel::get(int row) const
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