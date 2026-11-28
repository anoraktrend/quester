#include "qalbummodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>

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
            musicbrainz_albumartistid
        FROM albums
    )";

    refresh();
}

void QAlbumModel::setQuery(const QString &query)
{
    QString fullQuery = m_baseQuery;
    if (!query.isEmpty()) {
        fullQuery += " WHERE " + query;
    }
    fullQuery += " ORDER BY artist, year, album";
    QSqlQueryModel::setQuery(fullQuery, m_database->database());
    emit countChanged();
}

void QAlbumModel::setArtistFilter(const QString &artist)
{
    if (artist.isEmpty()) {
        setQuery("");
    } else {
        QString escaped = artist;
        escaped.replace("'", "''");
        setQuery(QString("artist = '%1'").arg(escaped));
    }
}

void QAlbumModel::refresh()
{
    setQuery("");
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
    return roles;
}

QVariant QAlbumModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    QSqlRecord record = this->record(index.row());

    switch (role) {
    case NameRole:
        return record.value("album");
    case ArtistRole:
        return record.value("artist");
    case AlbumArtistRole:
        return record.value("album_artist");
    case YearRole:
        return record.value("year");
    case TrackCountRole:
        return record.value("track_count");
    case TotalDurationRole:
        return record.value("total_duration");
    case CoverArtPathRole:
        return record.value("cover_art_path");
    case MusicBrainzAlbumIdRole:
        return record.value("musicbrainz_albumid");
    case MusicBrainzAlbumArtistIdRole:
        return record.value("musicbrainz_albumartistid");
    default:
        return QSqlQueryModel::data(index, role);
    }
}

QVariantMap QAlbumModel::get(int row) const
{
    QVariantMap map;
    if (row < 0 || row >= rowCount()) return map;

    QHash<int, QByteArray> roles = roleNames();
    QModelIndex idx = index(row, 0);

    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it) {
        map[QString::fromUtf8(it.value())] = data(idx, it.key());
    }

    return map;
}