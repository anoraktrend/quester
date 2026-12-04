#include "qplaylistmodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>

QPlaylistModel::QPlaylistModel(QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(nullptr)
{
}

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

    // For Qt::DisplayRole and Qt::EditRole, use base implementation
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return QSqlQueryModel::data(index, role);
    }

    // For custom roles, map roles to column names
    static QHash<int, QString> roleToColumn = {
        {IdRole, "id"},
        {NameRole, "name"},
        {DescriptionRole, "description"},
        {CreatedRole, "created"},
        {ModifiedRole, "modified"},
        {TrackCountRole, "track_count"}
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

int QPlaylistModel::columnIndexForName(const QString &name) const
{
    QSqlRecord record = QSqlQueryModel::record(0);
    for (int i = 0; i < record.count(); ++i) {
        if (record.fieldName(i) == name) {
            return i;
        }
    }
    return -1;
}

QVariantMap QPlaylistModel::get(int row) const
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