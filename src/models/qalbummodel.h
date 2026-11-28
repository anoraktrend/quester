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
        MusicBrainzAlbumArtistIdRole
    };
    Q_ENUM(Roles)

    explicit QAlbumModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QAlbumModel() override = default;

    void setQuery(const QString &query = QString());
    void setArtistFilter(const QString &artist);
    void refresh();

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    LibraryDatabase *m_database;
    QString m_baseQuery;
};

#endif // ALBUMMODEL_H