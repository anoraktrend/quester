#ifndef QTRACKMODEL_H
#define QTRACKMODEL_H

#include <QSqlQueryModel>
#include <QObject>

class LibraryDatabase;

class QTrackModel : public QSqlQueryModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        FilePathRole,
        TitleRole,
        ArtistRole,
        AlbumRole,
        DurationRole,
        TrackNumberRole,
        DiscNumberRole,
        YearRole,
        AlbumArtistRole,
        ComposerRole,
        GenreRole,
        BpmRole,
        CoverArtPathRole,
        MusicBrainzTrackIdRole,
        MusicBrainzArtistIdRole,
        MusicBrainzAlbumIdRole,
        PlayCountRole,
        LastPlayedRole,
        RatingRole
    };
    Q_ENUM(Roles)

    explicit QTrackModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QTrackModel() override = default;

    void setQuery(const QString &query = QString());
    void setFilter(const QString &filter);
    void setArtistFilter(const QString &artist);
    void setAlbumFilter(const QString &album, const QString &artist = QString());
    void setSearchQuery(const QString &query);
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

#endif // TRACKMODEL_H