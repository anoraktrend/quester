// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QUrl>

class QCollator;

//! Card model of all artists in the library: name, album/track counts and a
//! representative cover. Rebuilds (debounced) whenever the source changes,
//! so bulk metadata scans coalesce into a single refresh.
class ArtistsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QAbstractItemModel *sourceModel READ sourceModel WRITE setSourceModel
                   NOTIFY sourceModelChanged)

public:
    enum Roles { NameRole = Qt::UserRole + 1, TrackCountRole, AlbumCountRole, CoverUrlRole };
    Q_ENUM(Roles)

    explicit ArtistsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QAbstractItemModel *sourceModel() const;
    void setSourceModel(QAbstractItemModel *sourceModel);

Q_SIGNALS:
    void sourceModelChanged();

private:
    struct Entry {
        QString name;
        int trackCount = 0;
        int albumCount = 0;
        QUrl coverUrl;
        QSet<QString> albumSet; //!< scratch set used while aggregating
    };

    void scheduleRebuild();
    void rebuild();

    QAbstractItemModel *m_sourceModel = nullptr;
    QVector<Entry> m_entries;
    QTimer m_rebuildTimer;
};

//! Card model of albums — either all of them or the albums of one artist.
class AlbumsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QAbstractItemModel *sourceModel READ sourceModel WRITE setSourceModel
                   NOTIFY sourceModelChanged)
    //! Restricts the model to one artist; empty lists every album.
    Q_PROPERTY(QString artist READ artist WRITE setArtist NOTIFY artistChanged)

public:
    enum Roles { NameRole = Qt::UserRole + 1, ArtistRole, TrackCountRole, CoverUrlRole };
    Q_ENUM(Roles)

    explicit AlbumsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QAbstractItemModel *sourceModel() const;
    void setSourceModel(QAbstractItemModel *sourceModel);
    QString artist() const;
    void setArtist(const QString &artist);

Q_SIGNALS:
    void sourceModelChanged();
    void artistChanged();

private:
    struct Entry {
        QString name;
        QString artist;
        int trackCount = 0;
        QUrl coverUrl;
    };

    void scheduleRebuild();
    void rebuild();

    QAbstractItemModel *m_sourceModel = nullptr;
    QString m_artist;
    QVector<Entry> m_entries;
    QTimer m_rebuildTimer;
};
