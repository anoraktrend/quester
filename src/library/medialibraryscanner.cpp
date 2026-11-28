#include "medialibraryscanner.h"
#include <QThread>
#include <QTimer>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QFileInfo>
#include <QDateTime>
#include <QDebug>
#include <QCoreApplication>
#include <KDirWatch>
#include <QSqlQuery>

MediaLibraryScanner::MediaLibraryScanner(LibraryDatabase *database, QObject *parent)
    : QObject(parent)
    , m_database(database)
{
    m_workerThread.setObjectName("MediaLibraryScannerThread");

    // Debounce timer for batched file system events
    m_debounceTimer = new QTimer(this);
    m_debounceTimer->setSingleShot(true);
    m_debounceTimer->setInterval(500); // 500ms debounce
    connect(m_debounceTimer, &QTimer::timeout, this, &MediaLibraryScanner::processPendingChanges);

    setupFileWatchers();
}

MediaLibraryScanner::~MediaLibraryScanner()
{
    cancel();

    if (m_workerThread.isRunning()) {
        m_workerThread.quit();
        m_workerThread.wait(3000);
    }

    delete m_dirWatch;
}

void MediaLibraryScanner::setupFileWatchers()
{
    m_dirWatch = new KDirWatch(this);

    connect(m_dirWatch, &KDirWatch::dirty, this, [this](const QString &dir) {
        onDirChanged(dir);
    });

    connect(m_dirWatch, &KDirWatch::created, this, [this](const QString &file) {
        onFileChanged(file);
    });

    connect(m_dirWatch, &KDirWatch::deleted, this, [this](const QString &file) {
        onFileChanged(file);
    });
}

void MediaLibraryScanner::scanDirectories(const QStringList &directories)
{
    if (m_scanning.load()) {
        qWarning() << "Scan already in progress";
        return;
    }

    m_cancelRequested.store(false);
    m_scanning.store(true);

    QStringList validDirs;
    for (const QString &dir : directories) {
        QDir d(dir);
        if (d.exists()) {
            validDirs << QDir::cleanPath(dir);
            // Add to KDirWatch
            m_dirWatch->addDir(dir);
        } else {
            qWarning() << "Directory does not exist:" << dir;
            emit directoryError(dir, "Directory does not exist");
        }
    }

    {
        QMutexLocker locker(&m_watchMutex);
        m_watchDirectories = validDirs;
    }

    // Run scan in worker thread
    m_scanTask = [this, validDirs]() {
        ScanResult result;
        QElapsedTimer timer;
        timer.start();

        for (const QString &dir : validDirs) {
            if (m_cancelRequested.load()) break;

            emit scanStarted(dir);
            processDirectory(dir, true);

            // Check for cancellation between directories
            if (m_cancelRequested.load()) break;
        }

        result.elapsedMs = timer.elapsed();
        m_scanning.store(false);

        if (m_cancelRequested.load()) {
            m_cancelRequested.store(false);
            emit scanCancelled();
        } else {
            emit scanCompleted(result);
        }
    };

    // Move to worker thread and execute
    QMetaObject::invokeMethod(this, [this]() {
        m_scanTask();
    }, Qt::QueuedConnection);
}

void MediaLibraryScanner::scanDirectory(const QString &directory, bool recursive)
{
    if (m_scanning.load()) {
        qWarning() << "Scan already in progress";
        return;
    }

    QDir dir(directory);
    if (!dir.exists()) {
        emit directoryError(directory, "Directory does not exist");
        return;
    }

    m_cancelRequested.store(false);
    m_scanning.store(true);

    m_scanTask = [this, directory, recursive]() {
        ScanResult result;
        QElapsedTimer timer;
        timer.start();

        emit scanStarted(directory);
        processDirectory(directory, recursive);

        result.elapsedMs = timer.elapsed();
        m_scanning.store(false);
        emit scanCompleted(result);
    };

    QMetaObject::invokeMethod(this, [this]() {
        m_scanTask();
    }, Qt::QueuedConnection);
}

void MediaLibraryScanner::cancel()
{
    if (m_scanning.load()) {
        m_cancelRequested.store(true);
    }
}

bool MediaLibraryScanner::isScanning() const
{
    return m_scanning.load();
}

void MediaLibraryScanner::rescanAll()
{
    QStringList dirs;
    {
        QMutexLocker locker(&m_watchMutex);
        dirs = m_watchDirectories;
    }
    scanDirectories(dirs);
}

QStringList MediaLibraryScanner::watchedDirectories() const
{
    QMutexLocker locker(&m_watchMutex);
    return m_watchDirectories;
}

void MediaLibraryScanner::addWatchDirectory(const QString &directory)
{
    QDir dir(directory);
    if (!dir.exists()) {
        emit directoryError(directory, "Directory does not exist");
        return;
    }

    QString cleanPath = QDir::cleanPath(directory);

    {
        QMutexLocker locker(&m_watchMutex);
        if (!m_watchDirectories.contains(cleanPath)) {
            m_watchDirectories.append(cleanPath);
        }
    }

    m_dirWatch->addDir(cleanPath);

    // Optionally scan the new directory immediately
    // scanDirectory(cleanPath, true);
}

void MediaLibraryScanner::removeWatchDirectory(const QString &directory)
{
    QString cleanPath = QDir::cleanPath(directory);

    {
        QMutexLocker locker(&m_watchMutex);
        m_watchDirectories.removeAll(cleanPath);
    }

    m_dirWatch->removeDir(cleanPath);
}

QStringList MediaLibraryScanner::supportedExtensions()
{
    return {
        "mp3", "mp2", "mp1",
        "flac",
        "ogg", "oga", "opus",
        "m4a", "mp4", "aac",
        "ape",
        "wv",
        "wav"
    };
}

void MediaLibraryScanner::processDirectory(const QString &directory, bool recursive)
{
    QDir dir(directory);
    if (!dir.exists()) return;

    QDirIterator::IteratorFlags flags = QDirIterator::Subdirectories;
    if (!recursive) {
        flags = QDirIterator::NoIteratorFlags;
    }

    QDirIterator it(directory, supportedExtensions(), QDir::Files | QDir::NoSymLinks, flags);

    QStringList allFiles;
    while (it.hasNext()) {
        if (m_cancelRequested.load()) return;
        allFiles << it.next();
    }

    int total = allFiles.size();
    int current = 0;

    // Get existing tracks in this directory for comparison
    QStringList existingPaths = m_database->getFilePathsInDirectory(directory);

    QSet<QString> existingSet(existingPaths.begin(), existingPaths.end());
    QSet<QString> seenPaths;

    ScanResult result;

    for (const QString &filePath : allFiles) {
        if (m_cancelRequested.load()) break;

        current++;
        emit scanProgress(current, total, filePath);

        seenPaths.insert(filePath);

        if (existingSet.contains(filePath)) {
            // Check if file modified
            QFileInfo info(filePath);
            qint64 mtime = info.lastModified().toSecsSinceEpoch();
            qint64 size = info.size();

            // Get stored mtime and size
            std::optional<LibraryDatabase::Track> existingTrack = m_database->getTrackByPath(filePath);
            if (existingTrack && (existingTrack->fileMtime != mtime || existingTrack->fileSize != size)) {
                // File changed, re-extract metadata
                LibraryDatabase::Track track;
                processFile(filePath, track);
                if (track.id != -1) {
                    m_database->upsertTrack(track);
                    result.filesUpdated++;
                    emit fileUpdated(filePath, track);
                } else {
                    result.filesFailed++;
                    emit fileError(filePath, "Failed to extract metadata");
                }
            }
        } else {
            // New file
            LibraryDatabase::Track track;
            processFile(filePath, track);
            if (track.id != -1) {
                m_database->upsertTrack(track);
                result.filesAdded++;
                emit fileAdded(filePath, track);
            } else {
                result.filesFailed++;
                emit fileError(filePath, "Failed to extract metadata");
            }
        }

        result.filesFound++;
    }

    // Remove tracks that no longer exist
    for (const QString &oldPath : existingSet) {
        if (!seenPaths.contains(oldPath)) {
            m_database->removeTrack(oldPath);
            result.filesRemoved++;
            emit fileRemoved(oldPath);
        }
    }

    // Update scan state
    LibraryDatabase::ScanState state;
    state.directory = directory;
    state.lastScanned = QDateTime::currentSecsSinceEpoch();
    state.lastMtime = 0; // Could track max mtime
    state.fileCount = seenPaths.size();
    state.status = m_cancelRequested.load() ? "partial" : "complete";
    m_database->saveScanState(state);
}

void MediaLibraryScanner::processFile(const QString &filePath, LibraryDatabase::Track &track)
{
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return;
    }

    // Check extension
    if (!supportedExtensions().contains(info.suffix().toLower())) {
        return;
    }

    // Extract metadata
    auto meta = m_metadataExtractor.extract(filePath);
    if (!meta.has_value()) {
        qWarning() << "Failed to extract metadata from:" << filePath;
        return;
    }

    // Compute file hash
    QByteArray fileHash = TrackMetadata::computeFileHash(filePath);

    track.filePath = QDir::cleanPath(filePath);
    track.fileHash = fileHash;
    track.fileSize = info.size();
    track.fileMtime = info.lastModified().toSecsSinceEpoch();

    track.title = meta->title;
    track.artist = meta->artist;
    track.album = meta->album;
    track.albumArtist = meta->albumArtist;
    track.composer = meta->composer;
    track.genre = meta->genre;
    track.year = meta->year;
    track.trackNumber = meta->trackNumber;
    track.discNumber = meta->discNumber;
    track.bpm = meta->bpm;
    track.duration = meta->duration;

    track.lyrics = meta->lyrics;
    track.replayGainTrackGain = meta->replayGainTrackGain;
    track.replayGainTrackPeak = meta->replayGainTrackPeak;
    track.replayGainAlbumGain = meta->replayGainAlbumGain;
    track.replayGainAlbumPeak = meta->replayGainAlbumPeak;

    track.musicBrainzTrackId = meta->musicBrainzTrackId;
    track.musicBrainzArtistId = meta->musicBrainzArtistId;
    track.musicBrainzAlbumId = meta->musicBrainzAlbumId;
    track.musicBrainzAlbumArtistId = meta->musicBrainzAlbumArtistId;
    track.musicBrainzReleaseGroupId = meta->musicBrainzReleaseGroupId;
    track.musicBrainzWorkId = meta->musicBrainzWorkId;
    track.acoustIdFingerprint = meta->acoustIdFingerprint;
    track.acoustIdId = meta->acoustIdId;

    if (!meta->coverArtData.isEmpty()) {
        track.coverArtPath = ""; // Will be saved separately by CoverArtProvider
        track.coverArtMime = meta->coverArtMime;
        track.hasEmbeddedArt = meta->hasEmbeddedArt;
    }

    qint64 now = QDateTime::currentSecsSinceEpoch();
    track.dateAdded = now;
    track.dateModified = now;
}

bool MediaLibraryScanner::shouldProcessFile(const QFileInfo &info) const
{
    if (!info.isFile() || info.isSymLink()) return false;
    return supportedExtensions().contains(info.suffix().toLower());
}

void MediaLibraryScanner::onDirChanged(const QString &dir)
{
    QMutexLocker locker(&m_pendingMutex);
    m_pendingChanges.insert(dir);
    m_debounceTimer->start();
}

void MediaLibraryScanner::onFileChanged(const QString &file)
{
    QMutexLocker locker(&m_pendingMutex);
    m_pendingChanges.insert(file);
    m_debounceTimer->start();
}

void MediaLibraryScanner::processPendingChanges()
{
    QStringList changes;
    {
        QMutexLocker locker(&m_pendingMutex);
        changes = m_pendingChanges.values();
        m_pendingChanges.clear();
    }

    for (const QString &change : changes) {
        if (m_cancelRequested.load()) break;

        QFileInfo info(change);
        if (info.isDir()) {
            // Directory changed - rescan
            scanDirectory(change, true);
        } else if (info.exists()) {
            // File created or modified
            LibraryDatabase::Track track;
            processFile(change, track);
            if (track.id != -1) {
                auto existing = m_database->getTrackByPath(change);
                if (existing) {
                    m_database->upsertTrack(track);
                    emit fileUpdated(change, track);
                } else {
                    m_database->upsertTrack(track);
                    emit fileAdded(change, track);
                }
            }
        } else {
            // File deleted
            m_database->removeTrack(change);
            emit fileRemoved(change);
        }
    }
}