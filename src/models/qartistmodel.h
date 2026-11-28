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

    explicit QArtistModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QArtistModel() override = default;

    void refresh();

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    LibraryDatabase *m_database;
};

#endif // ARTISTMODEL_H