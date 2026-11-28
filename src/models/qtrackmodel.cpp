#include "qtrackmodel.h"
#include "librarydatabase.h"
#include <QSqlQuery>
#include <QSqlRecord>
#include <QDebug>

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
            play_count, last_played, rating
        FROM tracks
    )";

    refresh();
}

void QTrackModel::setQuery(const QString &query)
{
    QString fullQuery = m_baseQuery;
    if (!query.isEmpty()) {
        fullQuery += " WHERE " + query;
    }
    fullQuery += " ORDER BY artist, album, track_number";
    QSqlQueryModel::setQuery(fullQuery, m_database->database());
    emit countChanged();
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

void QTrackModel::setAlbumFilter(const QString &album, const QString &artist)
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
    return roles;
}

QVariant QTrackModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    QSqlRecord record = this->record(index.row());

    switch (role) {
    case IdRole:
        return record.value("id");
    case FilePathRole:
        return record.value("file_path");
    case TitleRole:
        return record.value("title");
    case ArtistRole:
        return record.value("artist");
    case AlbumRole:
        return record.value("album");
    case DurationRole:
        return record.value("duration");
    case TrackNumberRole:
        return record.value("track_number");
    case DiscNumberRole:
        return record.value("disc_number");
    case YearRole:
        return record.value("year");
    case AlbumArtistRole:
        return record.value("album_artist");
    case ComposerRole:
        return record.value("composer");
    case GenreRole:
        return record.value("genre");
    case BpmRole:
        return record.value("bpm");
    case CoverArtPathRole:
        return record.value("cover_art_path");
    case MusicBrainzTrackIdRole:
        return record.value("musicbrainz_trackid");
    case MusicBrainzArtistIdRole:
        return record.value("musicbrainz_artistid");
    case MusicBrainzAlbumIdRole:
        return record.value("musicbrainz_albumid");
    case PlayCountRole:
        return record.value("play_count");
    case LastPlayedRole:
        return record.value("last_played");
    case RatingRole:
        return record.value("rating");
    default:
        return QSqlQueryModel::data(index, role);
    }
}

QVariantMap QTrackModel::get(int row) const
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