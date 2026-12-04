#ifndef QARTISTMODEL_H
#define QARTISTMODEL_H

#include <QSqlQueryModel>
#include <QObject>

class LibraryDatabase;

class QArtistModel : public QSqlQueryModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        MusicBrainzIdRole,
        AlbumCountRole,
        TrackCountRole,
        FirstYearRole,
        LastYearRole,
        CoverArtPathRole
    };
    Q_ENUM(Roles)

    explicit QArtistModel(QObject *parent = nullptr);
    explicit QArtistModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QArtistModel() override = default;

    Q_INVOKABLE void refresh();
    // Filter artists by name
    Q_INVOKABLE void setSearchQuery(const QString &query);

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    LibraryDatabase *m_database;
    QString m_searchFilter;

    int columnIndexForName(const QString &name) const;
};

#endif // ARTISTMODEL_H