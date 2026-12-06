#ifndef LIBRARYDATABASE_H
#define LIBRARYDATABASE_H

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QHash>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QString>
#include <QStringList>
#include <QDir>
#include <QStandardPaths>
#include <QMutex>
#include <QThread>
#include <functional>
#include <optional>

class LibraryDatabase : public QObject
{
    Q_OBJECT
public:
    explicit LibraryDatabase(QObject *parent = nullptr);
    ~LibraryDatabase() override;

    // Non-copyable, non-movable
    LibraryDatabase(const LibraryDatabase&) = delete;
    LibraryDatabase& operator=(const LibraryDatabase&) = delete;
    LibraryDatabase(LibraryDatabase&&) = delete;
    LibraryDatabase& operator=(LibraryDatabase&&) = delete;

    // Initialization
    bool initialize(const QString &dbPath = QString());
    void close();

    // Schema version
    static constexpr int CURRENT_SCHEMA_VERSION = 3;
    int schemaVersion() const;

    // Track operations
    struct Track {
        qint64 id = -1;
        QString filePath;
        QByteArray fileHash;
        qint64 fileSize = 0;
        qint64 fileMtime = 0;

        QString title;
        QString artist;
        QString album;
        qint64 duration = 0;
        int trackNumber = 0;
        int discNumber = 0;
        int year = 0;

        QString albumArtist;
        QString composer;
        QString genre;
        int bpm = 0;

        QString lyrics;
        double replayGainTrackGain = 0.0;
        double replayGainTrackPeak = 0.0;
        double replayGainAlbumGain = 0.0;
        double replayGainAlbumPeak = 0.0;

        QString musicBrainzTrackId;
        QString musicBrainzArtistId;
        QString musicBrainzAlbumId;
        QString musicBrainzAlbumArtistId;
        QString musicBrainzReleaseGroupId;
        QString musicBrainzWorkId;
        QString acoustIdFingerprint;
        QString acoustIdId;

        QString coverArtPath;
        QString coverArtMime;
        int coverArtWidth = 0;
        int coverArtHeight = 0;
        bool hasEmbeddedArt = false;

        int playCount = 0;
        qint64 lastPlayed = 0;
        int skipCount = 0;
        int rating = 0;

        qint64 dateAdded = 0;
        qint64 dateModified = 0;

        QString jellyfinId;
        QString jellyfinServer;
    };

    // Insert or update a track (upsert by file_path)
    std::optional<qint64> upsertTrack(const Track &track);

    // Get track by ID
    std::optional<Track> getTrack(qint64 id) const;

    // Get track by file path
    std::optional<Track> getTrackByPath(const QString &filePath) const;

    // Remove track by file path
    bool removeTrack(const QString &filePath);

    // Remove tracks not in the given path list (for full resync)
    int removeTracksNotInPaths(const QStringList &paths);

    // Get all file paths in a directory (for scanner comparison)
    QStringList getFilePathsInDirectory(const QString &directory) const;

    // Search tracks
    QVariantList searchTracks(const QString &query, int limit = 100, int offset = 0) const;

    // Get all tracks (with optional filter)
    QVariantList getAllTracks(const QString &filter = QString(), int limit = -1, int offset = 0) const;
    QStringList getAllTrackFilePaths() const;
    QHash<QString, qint64> getGistAudioFeatureMtimes() const;
    QVariantList getGistAudioFeatures(const QString &filePath, qint64 sourceMtime) const;
    bool saveGistAudioFeatures(const QString &filePath, qint64 sourceMtime, const QVariantList &features);

    // Get tracks by artist
    QVariantList getTracksByArtist(const QString &artist, int limit = -1, int offset = 0) const;


    // Artist operations
    struct Artist {
        QString name;
        QString musicBrainzId;
        int albumCount = 0;
        int trackCount = 0;
        int firstYear = 0;
        int lastYear = 0;
    };

    QVariantList getAllArtists() const;
    std::optional<Artist> getArtist(const QString &name, const QString &musicBrainzId = QString()) const;

    // Album operations
    struct Album {
        QString name;
        QString artist;
        QString albumArtist;
        QString musicBrainzId;
        QString musicBrainzAlbumArtistId;
        int year = 0;
        int trackCount = 0;
        qint64 totalDuration = 0;
        QString coverArtPath;
    };

    Q_INVOKABLE QVariantList getAllAlbums() const;
    QVariantList getAlbumsByArtist(const QString &artist) const;
    std::optional<Album> getAlbum(const QString &name, const QString &artist, const QString &albumArtist = QString()) const;

    // QML: tracks of an album for "play album" (queue the full track list)
    Q_INVOKABLE QVariantList getTracksByAlbum(const QString &album,
                                              const QString &artist = QString(),
                                              int limit = -1,
                                              int offset = 0,
                                              const QString &musicBrainzAlbumId = QString(),
                                              int year = -1) const;

    // Genre operations
    QVariantList getAllGenres() const;

    // Statistics
    struct LibraryStats {
        int trackCount = 0;
        int artistCount = 0;
        int albumCount = 0;
        qint64 totalDuration = 0;
        qint64 totalSize = 0;
    };

    LibraryStats getLibraryStats() const;

    // Scan state persistence
    struct ScanState {
        QString directory;
        qint64 lastScanned = 0;
        qint64 lastMtime = 0;
        int fileCount = 0;
        QString status; // "complete", "partial", "error"
    };

    void saveScanState(const ScanState &state);
    std::optional<ScanState> getScanState(const QString &directory) const;
    QVariantList getAllScanStates() const;

    // Playback statistics
    void incrementPlayCount(qint64 trackId);
    void updateLastPlayed(qint64 trackId, qint64 timestamp);
    void incrementSkipCount(qint64 trackId);
    void setRating(qint64 trackId, int rating);

    // Jellyfin library source (schema v3). A track row is local (file_path
    // set), mapped (file_path + jellyfin_id), or streaming (file_path NULL,
    // jellyfin_id set). See docs/superpowers/specs/2026-12-05-jellyfin-
    // library-source-design.md for the lifecycle rules.
    std::optional<Track> getTrackByJellyfinId(const QString &jellyfinId) const;
    std::optional<qint64> findLocalTrackForJellyfinItem(
            const QString &title, const QString &album, const QString &albumArtist,
            const QString &artist, int trackNumber, const QString &musicBrainzTrackId) const;

    // O(1) batch matching: load every linkable local row once, then resolve
    // Jellyfin items against the in-memory index. Semantics identical to
    // findLocalTrackForJellyfinItem (MusicBrainz id first, then normalized
    // album/artist/track-number/title, lowest id on ties). Rebuild after the
    // local library changes (syncs link rows; scans add them).
    struct LocalTrackMatchIndex {
        QHash<QString, qint64> byMusicBrainzId;
        QHash<QString, qint64> byPosition; // album|artistKey|trackNumber (n > 0)
        QHash<QString, qint64> byTitle;    // album|artistKey|title
    };
    LocalTrackMatchIndex buildLocalTrackMatchIndex() const;
    std::optional<qint64> findLocalTrackForJellyfinItemInIndex(
            const LocalTrackMatchIndex &index, const QString &title, const QString &album,
            const QString &albumArtist, const QString &artist, int trackNumber,
            const QString &musicBrainzTrackId) const;
    LocalTrackMatchIndex buildLocalTrackMatchIndexUnlocked() const;

    bool linkJellyfinTrack(qint64 trackId, const QString &jellyfinId,
                           const QString &jellyfinServer);
    std::optional<qint64> insertStreamingTrack(const Track &track);
    bool updateStreamingTrack(const Track &track);
    int removeStaleStreamingTracks(const QStringList &jellyfinIdsToKeep);
    int reconcileJellyfinTracks();

    // Streaming rows are hidden from all queries while no Jellyfin session is
    // active (rows and history stay in the database — disconnect never deletes).
    void setJellyfinVisible(bool visible);
    bool jellyfinVisible() const { return m_jellyfinVisible; }
    void notifyLibraryChanged();

    // Transaction helpers
    bool transaction();
    bool commit();
    bool rollback();

    // Utility
    bool vacuum();
    QString lastError() const;

    // Get database connection for models
    QSqlDatabase database() const { return m_db; }

    // Get database path for creating separate connections
    QString databasePath() const { return m_dbPath; }

    // Execute a query with proper locking (for external use)
    template<typename Func>
    auto executeWithLock(Func &&func) const -> decltype(func(std::declval<QSqlDatabase&>()))
    {
        QMutexLocker locker(&m_mutex);
        return func(m_db);
    }

Q_SIGNALS:
    void trackAdded(qint64 trackId, const QVariantMap &track);
    void trackUpdated(qint64 trackId, const QVariantMap &track);
    void trackRemoved(const QString &filePath);
    void databaseError(const QString &error);
    void libraryChanged();
    void jellyfinVisibilityChanged();

protected:
    void createTables();
    void createIndexes();
    void createViews();
    void runMigrations();

public:
    Track trackFromQuery(const QSqlQuery &query) const;
    QVariantMap trackToMap(const Track &track) const;
    QVariantMap artistToMap(const Artist &artist) const;
    QVariantMap albumToMap(const Album &album) const;

public:
    // Database and mutex (public for external components like playlist manager)
    QSqlDatabase m_db;
    mutable QMutex m_mutex;

private:
    std::optional<qint64> findLocalTrackForJellyfinItemUnlocked(
            const QString &title, const QString &album, const QString &albumArtist,
            const QString &artist, int trackNumber, const QString &musicBrainzTrackId) const;
    static QString normalizeMatchKey(const QString &value);
    static QString artistMatchKey(const QString &albumArtist, const QString &artist);
    bool m_jellyfinVisible = true;
    int m_schemaVersion = 0;
    QString m_dbPath;
};

#endif // LIBRARYDATABASE_H