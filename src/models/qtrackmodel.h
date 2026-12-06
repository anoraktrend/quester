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
        RatingRole,
        JellyfinIdRole,
        PlaybackUrlRole
    };
    Q_ENUM(Roles)

    explicit QTrackModel(QObject *parent = nullptr);
    explicit QTrackModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QTrackModel() override = default;

    Q_INVOKABLE void setQuery(const QString &query = QString());
    Q_INVOKABLE void setFilter(const QString &filter);
    Q_INVOKABLE void setArtistFilter(const QString &artist);
    Q_INVOKABLE void setAlbumFilter(const QString &album,
                                    const QString &artist = QString(),
                                    const QString &musicBrainzAlbumId = QString(),
                                    int year = -1);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void refresh();

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();
    void filterChanged(const QString &filter);

private:
    LibraryDatabase *m_database;
    QString m_baseQuery;

    int columnIndexForName(const QString &name) const;
};

#endif // TRACKMODEL_H