#ifndef QPLAYLISTMODEL_H
#define QPLAYLISTMODEL_H

#include <QSqlQueryModel>
#include <QObject>

class LibraryDatabase;

class QPlaylistModel : public QSqlQueryModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        DescriptionRole,
        CreatedRole,
        ModifiedRole,
        TrackCountRole
    };
    Q_ENUM(Roles)

    explicit QPlaylistModel(QObject *parent = nullptr);
    explicit QPlaylistModel(LibraryDatabase *database, QObject *parent = nullptr);
    ~QPlaylistModel() override = default;

    Q_INVOKABLE void refresh();

    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;

    Q_INVOKABLE QVariantMap get(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    LibraryDatabase *m_database;

    int columnIndexForName(const QString &name) const;
};

#endif // PLAYLISTMODEL_H