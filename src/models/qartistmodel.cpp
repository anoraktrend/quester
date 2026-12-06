#include "qartistmodel.h"
#include "librarydatabase.h"
#include <QSqlRecord>
#include <QDebug>
#include <QSqlQuery>

QArtistModel::QArtistModel(QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(nullptr)
{
}

QArtistModel::QArtistModel(LibraryDatabase *database, QObject *parent)
    : QSqlQueryModel(parent)
    , m_database(database)
{
    // Auto-refresh when database changes
    if (m_database) {
        connect(m_database, &LibraryDatabase::trackAdded, this, &QArtistModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackUpdated, this, &QArtistModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::trackRemoved, this, &QArtistModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::libraryChanged, this, &QArtistModel::refresh, Qt::QueuedConnection);
        connect(m_database, &LibraryDatabase::jellyfinVisibilityChanged, this, &QArtistModel::refresh, Qt::QueuedConnection);
    }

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
            last_year,
            jellyfin_only
        FROM artists
    )";
    QStringList clauses;
    if (!m_searchFilter.isEmpty()) {
        QString escaped = m_searchFilter;
        escaped.replace("'", "''");
        clauses << QString("artist LIKE '%%1%'").arg(escaped);
    }
    // Jellyfin-only artists hide while no Jellyfin session is active.
    if (m_database && !m_database->jellyfinVisible()) {
        clauses << QStringLiteral("NOT jellyfin_only");
    }
    if (!clauses.isEmpty()) {
        query += " WHERE " + clauses.join(" AND ");
    }
    query += " ORDER BY artist";
    QSqlQueryModel::setQuery(query, m_database->database());
    emit countChanged();
}

void QArtistModel::setSearchQuery(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (m_searchFilter == trimmed)
        return;
    m_searchFilter = trimmed;
    refresh();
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
    roles[CoverArtPathRole] = "coverArtPath";
    return roles;
}

QVariant QArtistModel::data(const QModelIndex &index, int role) const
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
        {NameRole, "artist"},
        {MusicBrainzIdRole, "musicbrainz_artistid"},
        {AlbumCountRole, "album_count"},
        {TrackCountRole, "track_count"},
        {FirstYearRole, "first_year"},
        {LastYearRole, "last_year"}
    };

    auto it = roleToColumn.find(role);
    if (it != roleToColumn.end()) {
        int column = columnIndexForName(*it);
        if (column >= 0) {
            QModelIndex columnIndex = index.siblingAtColumn(column);
            return QSqlQueryModel::data(columnIndex, Qt::DisplayRole);
        }
    }

    // CoverArtPathRole requires a database query
    if (role == CoverArtPathRole) {
        QSqlRecord record = QSqlQueryModel::record(index.row());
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

    return QSqlQueryModel::data(index, role);
}

int QArtistModel::columnIndexForName(const QString &name) const
{
    QSqlRecord record = QSqlQueryModel::record(0);
    for (int i = 0; i < record.count(); ++i) {
        if (record.fieldName(i) == name) {
            return i;
        }
    }
    return -1;
}


QVariantMap QArtistModel::get(int row) const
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

