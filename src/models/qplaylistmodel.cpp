#include "qplaylistmodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>

QPlaylistModel::QPlaylistModel(LibraryDatabase *database, QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(database)
{
    refresh();
}

void QPlaylistModel::refresh()
{
    QString query = R"(
        SELECT
            p.id,
            p.name,
            p.description,
            p.created,
            p.modified,
            COUNT(pt.track_id) as track_count
        FROM playlists p
        LEFT JOIN playlist_tracks pt ON p.id = pt.playlist_id
        GROUP BY p.id
        ORDER BY p.name
    )";
    QSqlQueryModel::setQuery(query, m_database->database());
    emit countChanged();
}

QHash<int, QByteArray> QPlaylistModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[IdRole] = "playlistId";
    roles[NameRole] = "name";
    roles[DescriptionRole] = "description";
    roles[CreatedRole] = "created";
    roles[ModifiedRole] = "modified";
    roles[TrackCountRole] = "trackCount";
    return roles;
}

QVariant QPlaylistModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return QVariant();
    }

    QSqlRecord record = this->record(index.row());

    switch (role) {
    case IdRole:
        return record.value("id");
    case NameRole:
        return record.value("name");
    case DescriptionRole:
        return record.value("description");
    case CreatedRole:
        return record.value("created");
    case ModifiedRole:
        return record.value("modified");
    case TrackCountRole:
        return record.value("track_count");
    default:
        return QSqlQueryModel::data(index, role);
    }
}

QVariantMap QPlaylistModel::get(int row) const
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