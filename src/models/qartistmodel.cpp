#include "qartistmodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>

QArtistModel::QArtistModel(LibraryDatabase *database, QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(database)
{
    refresh();
}

void QArtistModel::refresh()
{
    QString query = R"(
        SELECT
            artist,
            musicbrainz_artistid,
            album_count,
            track_count,
            first_year,
            last_year
        FROM artists
        ORDER BY artist
    )";
    QSqlQueryModel::setQuery(query, m_database->database());
    emit countChanged();
}

QHash<int, QByteArray> QArtistModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[MusicBrainzIdRole] = "musicBrainzId";
    roles[AlbumCountRole] = "albumCount";
    roles[TrackCountRole] = "trackCount";
    roles[FirstYearRole] = "firstYear";
    roles[LastYearRole] = "lastYear";
    roles[CoverArtPathRole] = "coverArtPath"; // Could be computed from first album
    return roles;
}

QVariant QArtistModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    QSqlRecord record = this->record(index.row());

    switch (role) {
    case NameRole:
        return record.value("artist");
    case MusicBrainzIdRole:
        return record.value("musicbrainz_artistid");
    case AlbumCountRole:
        return record.value("album_count");
    case TrackCountRole:
        return record.value("track_count");
    case FirstYearRole:
        return record.value("first_year");
    case LastYearRole:
        return record.value("last_year");
    case CoverArtPathRole: {
        // Try to get cover art from first album of this artist
        QString artist = record.value("artist").toString();
        QString mbid = record.value("musicbrainz_artistid").toString();
        QSqlQuery query(m_database->database());
        query.prepare("SELECT cover_art_path FROM albums WHERE artist = ? AND cover_art_path IS NOT NULL AND cover_art_path != '' LIMIT 1");
        query.addBindValue(artist);
        if (query.exec() && query.next()) {
            return query.value(0).toString();
        }
        return QString();
    }
    default:
        return QSqlQueryModel::data(index, role);
    }
}

QVariantMap QArtistModel::get(int row) const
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