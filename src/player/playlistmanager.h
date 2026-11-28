#ifndef PLAYLISTMANAGER_H
#define PLAYLISTMANAGER_H

#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QVariantList>

class LibraryDatabase;

class PlaylistManager : public QObject
{
    Q_OBJECT
public:
    struct Playlist {
        qint64 id = -1;
        QString name;
        QString description;
        qint64 created = 0;
        qint64 modified = 0;
        int trackCount = 0;
    };

    struct PlaylistTrack {
        qint64 trackId = -1;
        int position = 0;
        QUrl url;
        QVariantMap metadata;
    };

    explicit PlaylistManager(LibraryDatabase *database, QObject *parent = nullptr);
    ~PlaylistManager() override;

    // Playlist operations
    Q_INVOKABLE QVariantList getAllPlaylists() const;
    Q_INVOKABLE std::optional<Playlist> getPlaylist(qint64 id) const;
    Q_INVOKABLE std::optional<Playlist> getPlaylistByName(const QString &name) const;
    Q_INVOKABLE qint64 createPlaylist(const QString &name, const QString &description = QString());
    Q_INVOKABLE bool renamePlaylist(qint64 id, const QString &newName);
    Q_INVOKABLE bool deletePlaylist(qint64 id);

    // Track operations within playlist
    Q_INVOKABLE QVariantList getPlaylistTracks(qint64 playlistId) const;
    Q_INVOKABLE bool addTrackToPlaylist(qint64 playlistId, qint64 trackId, const QUrl &url, const QVariantMap &metadata);
    Q_INVOKABLE bool removeTrackFromPlaylist(qint64 playlistId, qint64 trackId);
    Q_INVOKABLE bool moveTrackInPlaylist(qint64 playlistId, qint64 trackId, int newPosition);
    Q_INVOKABLE void clearPlaylist(qint64 playlistId);

    // Import/Export
    Q_INVOKABLE bool importM3U(const QString &filePath, const QString &playlistName);
    Q_INVOKABLE bool exportM3U(qint64 playlistId, const QString &filePath);
    Q_INVOKABLE bool importJSON(const QString &filePath);
    Q_INVOKABLE bool exportJSON(qint64 playlistId, const QString &filePath);

    // Load playlist into queue
    Q_INVOKABLE void loadPlaylistToQueue(qint64 playlistId);

Q_SIGNALS:
    void playlistCreated(qint64 id, const QString &name);
    void playlistUpdated(qint64 id);
    void playlistDeleted(qint64 id);
    void playlistTracksChanged(qint64 playlistId);

private:
    LibraryDatabase *m_database;
};

#endif // PLAYLISTMANAGER_H