// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QStandardPaths>
#include <QDir>
#include <QVariantMap>
#include <QVariantList>
#include <QDateTime>

//! Local SQLite database for library persistence (inspired by Quester 1's library cache)
//!
//! Stores tracks, albums, artists with metadata for instant startup restore.
//! Uses WAL mode for concurrent read/write access.
class PlaylistModel; // forward declaration

class LibraryDatabase : public QObject
{
    Q_OBJECT
public:
    explicit LibraryDatabase(QObject *parent = nullptr);
    ~LibraryDatabase() override;

    bool initialize();

    // Track operations
    bool addTrack(const QVariantMap &track);
    bool updateTrack(const QString &path, const QVariantMap &track);
    bool removeTrack(const QString &path);
    QVariantList getAllTracks() const;
    QVariantMap getTrack(const QString &path) const;
    int trackCount() const;

    // Album operations
    QVariantList getAlbums() const;
    QVariantList getAlbumsByArtist(const QString &artist) const;

    // Artist operations
    QVariantList getArtists() const;

    // Statistics
    QVariantMap getStatistics() const;

    // Cache management
    bool clearCache();
    QDateTime lastScanTime() const;
    void setLastScanTime(const QDateTime &time);

    // Bulk save from playlist model
    void saveLibraryToDatabase(class PlaylistModel *playlist);

private:
    bool createTables();
    QSqlDatabase m_db;
    QString m_dbPath;

    static QString generateAlbumKey(const QString &artist, const QString &album);
};