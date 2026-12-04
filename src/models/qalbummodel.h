#ifndef QALBUMMODEL_H
#define QALBUMMODEL_H

#include <QSqlQueryModel>
#include <QObject>

class LibraryDatabase;

class QAlbumModel : public QSqlQueryModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        ArtistRole,
        AlbumArtistRole,
        YearRole,
        TrackCountRole,
        TotalDurationRole,
        CoverArtPathRole,
        MusicBrainzAlbumIdRole,
        MusicBrainzAlbumArtistIdRole,
        FilePathRole,
        TrackIdRole
    };
    Q_ENUM(Roles)

    explicit QAlbumModel(QObject *parent = nullptr);
    explicit QAlbumModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QAlbumModel() override = default;

    Q_INVOKABLE void setQuery(const QString &query = QString());
    Q_INVOKABLE void setArtistFilter(const QString &artist);
    // Filter albums by text (matches album, artist, album_artist)
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void refresh();

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    LibraryDatabase *m_database;
    QString m_baseQuery;
    QString m_artistFilter;
    QString m_searchFilter;

    // Rebuilds the WHERE clause from m_artistFilter + m_searchFilter
    void applyFilters();

    int columnIndexForName(const QString &name) const;
};

#endif // ALBUMMODEL_H