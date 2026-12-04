#ifndef QQUEUEMODEL_H
#define QQUEUEMODEL_H

#include <QAbstractListModel>
#include <QObject>
#include <QVariantMap>
#include <QUrl>

class QueueManager;

class QQueueModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)

public:
    enum Roles {
        UrlRole = Qt::UserRole + 1,
        TitleRole,
        ArtistRole,
        AlbumRole,
        DurationRole,
        CoverArtPathRole,
        TrackIdRole,
        IsCurrentRole
    };
    Q_ENUM(Roles)

    explicit QQueueModel(QObject *parent = nullptr);
    explicit QQueueModel(QueueManager *queueManager, QObject *parent = nullptr);
    ~QQueueModel() override = default;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int currentIndex() const;

    Q_INVOKABLE QVariantMap get(int row) const;
    // Row index of the first queue item whose album matches (for section headers)
    Q_INVOKABLE int firstIndexOfSection(const QString &album) const;

public Q_SLOTS:
    void onQueueChanged();
    void onCurrentIndexChanged();

Q_SIGNALS:
    void countChanged();
    void currentIndexChanged();

private:
    QueueManager *m_queueManager;
};

#endif // QUEUEMODEL_H