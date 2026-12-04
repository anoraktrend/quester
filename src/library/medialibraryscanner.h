#ifndef MEDIALIBRARYSCANNER_H
#define MEDIALIBRARYSCANNER_H

#include <QObject>
#include <QFuture>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QMutex>
#include <QTimer>
#include <QSet>
#include <atomic>
#include <functional>
#include <optional>

#include "librarydatabase.h"
#include "trackmetadata.h"
#include "coverartprovider.h"

class KDirWatch;

class MediaLibraryScanner : public QObject
{
    Q_OBJECT
public:
    explicit MediaLibraryScanner(LibraryDatabase *database, CoverArtProvider *coverArtProvider, QObject *parent = nullptr);
    ~MediaLibraryScanner() override;

    struct ScanResult {
        int filesFound = 0;
        int filesAdded = 0;
        int filesUpdated = 0;
        int filesRemoved = 0;
        int filesFailed = 0;
        qint64 elapsedMs = 0;
    };

    // Start scanning directories
    Q_INVOKABLE void scanDirectories(const QStringList &directories);

    // Scan a single directory (non-recursive, for manual refresh)
    Q_INVOKABLE void scanDirectory(const QString &directory, bool recursive = true);

    // Cancel ongoing scan
    void cancel();

    // Check if scan is in progress
    bool isScanning() const;

    // Force rescan all watched directories
    Q_INVOKABLE void rescanAll();

    // Get watched directories
    QStringList watchedDirectories() const;

    // Add directory to watch list
    void addWatchDirectory(const QString &directory);

    // Remove directory from watch list
    void removeWatchDirectory(const QString &directory);

    // Supported audio file extensions
    static QStringList supportedExtensions();

Q_SIGNALS:
    void scanStarted(const QString &directory);
    void scanProgress(int current, int total, const QString &currentFile);
    void scanCompleted(const ScanResult &result);
    void scanCancelled();
    void fileAdded(const QString &filePath, const LibraryDatabase::Track &track);
    void fileUpdated(const QString &filePath, const LibraryDatabase::Track &track);
    void fileRemoved(const QString &filePath);
    void fileError(const QString &filePath, const QString &error);
    void directoryError(const QString &directory, const QString &error);
    void trackAdded(qint64 trackId, const QVariantMap &track);
    void trackUpdated(qint64 trackId, const QVariantMap &track);

private:
    void processDirectory(const QString &directory, bool recursive, ScanResult &result, QSqlDatabase &db);
    void processFile(const QString &filePath, LibraryDatabase::Track &track);
    bool shouldProcessFile(const QFileInfo &info) const;
    QString getRelativePath(const QString &filePath, const QString &baseDir) const;

    // Internal scan implementation (called from worker thread)
    void scanDirectoriesImpl(const QStringList &directories);
    void scanDirectoryImpl(const QString &directory, bool recursive);

    // Create a separate database connection for background scanning
    QSqlDatabase createBackgroundConnection();

    // Upsert track using a specific database connection (for background scanning)
    std::optional<qint64> upsertTrackWithConnection(QSqlDatabase &db, const LibraryDatabase::Track &track);

    LibraryDatabase *m_database;
    TrackMetadata m_metadataExtractor;
    CoverArtProvider *m_coverArtProvider = nullptr;

    KDirWatch *m_dirWatch = nullptr;

    QStringList m_watchDirectories;
    mutable QMutex m_watchMutex;

    std::atomic<bool> m_cancelRequested{false};
    std::atomic<bool> m_scanning{false};

    QFuture<void> m_scanFuture;

    // Debounce timer for file system events
    QTimer *m_debounceTimer = nullptr;
    QSet<QString> m_pendingChanges;
    mutable QMutex m_pendingMutex;

    void setupFileWatchers();
    void onDirChanged(const QString &dir);
    void onFileChanged(const QString &file);
    void processPendingChanges();
};

#endif // MEDIALIBRARYSCANNER_H