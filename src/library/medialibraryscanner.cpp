#include "medialibraryscanner.h"
#include <QtConcurrent/QtConcurrent>
#include <QTimer>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QFileInfo>
#include <QDateTime>
#include <QDebug>
#include <QCoreApplication>
#include <KDirWatch>
#include <QSqlQuery>

MediaLibraryScanner::MediaLibraryScanner(LibraryDatabase *database, CoverArtProvider *coverArtProvider, QObject *parent)
    : QObject(parent)
    , m_database(database)
    , m_coverArtProvider(coverArtProvider)
{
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

    if (m_scanFuture.isRunning()) {
        m_scanFuture.waitForFinished();
    }

    delete m_dirWatch;
}

QSqlDatabase MediaLibraryScanner::createBackgroundConnection()
{
    QString dbPath = m_database->databasePath();
    // Use pointer address as unique connection name
    QString connectionName = QString("scanner_connection_%1").arg(reinterpret_cast<quintptr>(QThread::currentThread()));
    
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    db.setDatabaseName(dbPath);
    
    if (!db.open()) {
        qCritical() << "Failed to open background database connection:" << db.lastError().text();
        return QSqlDatabase();
    }
    
    // Enable WAL mode for better concurrency
    QSqlQuery query(db);
    query.exec("PRAGMA journal_mode=WAL;");
    query.exec("PRAGMA synchronous=NORMAL;");
    query.exec("PRAGMA cache_size=-32768;"); // 32MB cache
    query.exec("PRAGMA temp_store=MEMORY;");
    query.exec("PRAGMA foreign_keys=ON;");
    // The Jellyfin sync writes on the main connection while this one scans —
    // wait for the lock instead of failing the upsert instantly.
    query.exec("PRAGMA busy_timeout=5000;");

    return db;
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
    qDebug() << "MediaLibraryScanner::scanDirectories called with" << directories.size() << "directories";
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

    // Run scan in background thread using QtConcurrent
    m_scanFuture = QtConcurrent::run([this, validDirs]() {
        scanDirectoriesImpl(validDirs);
    });
}

void MediaLibraryScanner::scanDirectoriesImpl(const QStringList &directories)
{
    // Create background database connection
    QSqlDatabase db = createBackgroundConnection();
    if (!db.isValid() || !db.isOpen()) {
        qCritical() << "Failed to create background database connection";
        m_scanning.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            emit scanCancelled();
        }, Qt::QueuedConnection);
        return;
    }

    ScanResult result;
    QElapsedTimer timer;
    timer.start();

    for (const QString &dir : directories) {
        if (m_cancelRequested.load()) break;

        // Emit scanStarted from main thread
        QMetaObject::invokeMethod(this, [this, dir]() {
            emit scanStarted(dir);
        }, Qt::QueuedConnection);

        processDirectory(dir, true, result, db);

        // Check for cancellation between directories
        if (m_cancelRequested.load()) break;
    }

    result.elapsedMs = timer.elapsed();
    m_scanning.store(false);

    // Clean up background connection
    QString connectionName = db.connectionName();
    
    // Ensure all pending operations are completed
    if (db.isOpen()) {
        db.commit();
        QThread::msleep(10); // Give time for pending operations
    }
    
    db.close();
    QSqlDatabase::removeDatabase(connectionName);

    if (m_cancelRequested.load()) {
        m_cancelRequested.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            emit scanCancelled();
        }, Qt::QueuedConnection);
    } else {
        // Copy result to avoid race conditions
        ScanResult finalResult = result;
        QMetaObject::invokeMethod(this, [this, finalResult]() {
            emit scanCompleted(finalResult);
        }, Qt::QueuedConnection);
    }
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

    // Run scan in background thread using QtConcurrent
    m_scanFuture = QtConcurrent::run([this, directory, recursive]() {
        scanDirectoryImpl(directory, recursive);
    });
}

void MediaLibraryScanner::scanDirectoryImpl(const QString &directory, bool recursive)
{
    // Create background database connection
    QSqlDatabase db = createBackgroundConnection();
    if (!db.isValid() || !db.isOpen()) {
        qCritical() << "Failed to create background database connection";
        m_scanning.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            emit scanCancelled();
        }, Qt::QueuedConnection);
        return;
    }

    ScanResult result;
    QElapsedTimer timer;
    timer.start();

    QMetaObject::invokeMethod(this, [this, directory]() {
        emit scanStarted(directory);
    }, Qt::QueuedConnection);

    processDirectory(directory, recursive, result, db);

    result.elapsedMs = timer.elapsed();
    m_scanning.store(false);

    // Clean up background connection
    QString connectionName = db.connectionName();
    db.close();
    QSqlDatabase::removeDatabase(connectionName);

    ScanResult finalResult = result;
    QMetaObject::invokeMethod(this, [this, finalResult]() {
        emit scanCompleted(finalResult);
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
        "*.mp3", "*.mp2", "*.mp1",
        "*.flac",
        "*.ogg", "*.oga", "*.opus",
        "*.m4a", "*.mp4", "*.aac",
        "*.ape",
        "*.wv",
        "*.wav"
    };
}

void MediaLibraryScanner::processDirectory(const QString &directory, bool recursive, ScanResult &result, QSqlDatabase &db)
{
    qDebug() << "MediaLibraryScanner::processDirectory called for" << directory << "recursive:" << recursive;
    QDir dir(directory);
    if (!dir.exists()) {
        qDebug() << "Directory does not exist:" << directory;
        return;
    }

    QDirIterator::IteratorFlags flags = QDirIterator::Subdirectories;
    if (!recursive) {
        flags = QDirIterator::NoIteratorFlags;
    }

    QStringList filters = supportedExtensions();
    qDebug() << "Supported extensions:" << filters;

    QDirIterator it(directory, filters, QDir::Files | QDir::NoSymLinks, flags);

    QStringList allFiles;
    while (it.hasNext()) {
        if (m_cancelRequested.load()) return;
        allFiles << it.next();
    }

    qDebug() << "Found" << allFiles.size() << "files in" << directory;

    int total = allFiles.size();
    int current = 0;

    // Get existing tracks in this directory for comparison (using background connection)
    QStringList existingPaths;
    {
        QSqlQuery query(db);
        query.prepare("SELECT file_path FROM tracks WHERE file_path LIKE ?");
        query.addBindValue(directory + "%");
        if (query.exec()) {
            while (query.next()) {
                existingPaths << query.value(0).toString();
            }
        }
    }

    QSet<QString> existingSet(existingPaths.begin(), existingPaths.end());
    QSet<QString> seenPaths;

    for (const QString &filePath : allFiles) {
        if (m_cancelRequested.load()) break;

        current++;
        QMetaObject::invokeMethod(this, [this, current, total, filePath]() {
            emit scanProgress(current, total, filePath);
        }, Qt::QueuedConnection);

        seenPaths.insert(filePath);

        if (existingSet.contains(filePath)) {
            // Check if file modified
            QFileInfo info(filePath);
            qint64 mtime = info.lastModified().toSecsSinceEpoch();
            qint64 size = info.size();

            // Get stored mtime and size (using background connection)
            std::optional<LibraryDatabase::Track> existingTrack;
            {
                QSqlQuery query(db);
                query.prepare("SELECT * FROM tracks WHERE file_path = ?");
                query.addBindValue(filePath);
                if (query.exec() && query.next()) {
                    existingTrack = m_database->trackFromQuery(query);
                }
            }
            bool metadataRefreshNeeded = existingTrack && existingTrack->discNumber < 0;
            bool fileModified = existingTrack && (existingTrack->fileMtime != mtime || existingTrack->fileSize != size);
            bool thumbnailMissing = false;
            if (existingTrack && !existingTrack->coverArtPath.isEmpty()) {
                QString thumbPath = existingTrack->coverArtPath;
                if (thumbPath.startsWith("file://")) {
                    thumbPath = thumbPath.mid(7); // Remove "file://" prefix
                }
                thumbnailMissing = !QFile::exists(thumbPath);
            }

            if (fileModified || thumbnailMissing || metadataRefreshNeeded) {
                // File changed or thumbnail missing, re-extract metadata
                LibraryDatabase::Track track;
                processFile(filePath, track);
                auto trackId = upsertTrackWithConnection(db, track);
                if (trackId.has_value()) {
                    track.id = trackId.value();
                    result.filesUpdated++;
                    QMetaObject::invokeMethod(this, [this, filePath, track]() {
                        emit fileUpdated(filePath, track);
                    }, Qt::QueuedConnection);
                } else {
                    result.filesFailed++;
                    QMetaObject::invokeMethod(this, [this, filePath]() {
                        emit fileError(filePath, "Failed to upsert track");
                    }, Qt::QueuedConnection);
                }
            }
        } else {
            // New file
            LibraryDatabase::Track track;
            processFile(filePath, track);
            auto trackId = upsertTrackWithConnection(db, track);
            if (trackId.has_value()) {
                track.id = trackId.value();
                result.filesAdded++;
                QMetaObject::invokeMethod(this, [this, filePath, track]() {
                    emit fileAdded(filePath, track);
                }, Qt::QueuedConnection);
            } else {
                result.filesFailed++;
                QMetaObject::invokeMethod(this, [this, filePath]() {
                    emit fileError(filePath, "Failed to upsert track");
                }, Qt::QueuedConnection);
            }
        }

        result.filesFound++;
    }

    // Remove tracks that no longer exist (using background connection).
    // Rows carrying a Jellyfin identity are demoted to streaming instead of
    // deleted — the remote copy keeps the track alive, history intact.
    for (const QString &oldPath : existingSet) {
        if (!seenPaths.contains(oldPath)) {
            QSqlQuery query(db);
            query.prepare("UPDATE tracks SET file_path = NULL, file_hash = NULL,"
                          " file_size = 0, file_mtime = 0"
                          " WHERE file_path = ? AND jellyfin_id IS NOT NULL");
            query.addBindValue(oldPath);
            const bool demoted = query.exec() && query.numRowsAffected() > 0;
            if (demoted) {
                QMetaObject::invokeMethod(this, [this, oldPath]() {
                    emit fileRemoved(oldPath);
                }, Qt::QueuedConnection);
                continue;
            }

            query.prepare("DELETE FROM tracks WHERE file_path = ? AND jellyfin_id IS NULL");
            query.addBindValue(oldPath);
            if (query.exec() && query.numRowsAffected() > 0) {
                result.filesRemoved++;
                QMetaObject::invokeMethod(this, [this, oldPath]() {
                    emit fileRemoved(oldPath);
                }, Qt::QueuedConnection);
            }
        }
    }

    // Update scan state (using background connection)
    {
        QSqlQuery query(db);
        query.prepare(R"(
            INSERT OR REPLACE INTO scan_state (directory, last_scanned, last_mtime, file_count, status)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        )");
        query.addBindValue(directory);
        query.addBindValue(QDateTime::currentSecsSinceEpoch());
        query.addBindValue(qint64(0));
        query.addBindValue(seenPaths.size());
        query.addBindValue(m_cancelRequested.load() ? "partial" : "complete");
        query.exec();
    }
}

std::optional<qint64> MediaLibraryScanner::upsertTrackWithConnection(QSqlDatabase &db, const LibraryDatabase::Track &track)
{
    QSqlQuery query(db);

    // Check if track exists
    query.prepare("SELECT id FROM tracks WHERE file_path = ?");
    query.addBindValue(track.filePath);
    if (!query.exec()) {
        qWarning() << "Failed to check existing track:" << query.lastError().text();
        return std::nullopt;
    }

    qint64 trackId = -1;
    bool isNew = false;
    qint64 now = QDateTime::currentSecsSinceEpoch();

    if (query.next()) {
        trackId = query.value(0).toLongLong();
    } else {
        isNew = true;
    }

    if (isNew) {
        // Insert new track
        query.prepare(R"(
            INSERT INTO tracks (
                file_path, file_hash, file_size, file_mtime,
                title, artist, album, duration, track_number, disc_number, year,
                album_artist, composer, genre, bpm,
                lyrics, replaygain_track_gain, replaygain_track_peak,
                replaygain_album_gain, replaygain_album_peak,
                musicbrainz_trackid, musicbrainz_artistid, musicbrainz_albumid,
                musicbrainz_albumartistid, musicbrainz_releasegroupid, musicbrainz_workid,
                acoustid_fingerprint, acoustid_id,
                cover_art_path, cover_art_mime, cover_art_width, cover_art_height, has_embedded_art,
                play_count, last_played, skip_count, rating,
                date_added, date_modified
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        )");

        query.addBindValue(track.filePath);
        query.addBindValue(track.fileHash);
        query.addBindValue(track.fileSize);
        query.addBindValue(track.fileMtime);
        query.addBindValue(track.title);
        query.addBindValue(track.artist);
        query.addBindValue(track.album);
        query.addBindValue(track.duration);
        query.addBindValue(track.trackNumber);
        query.addBindValue(track.discNumber);
        query.addBindValue(track.year);
        query.addBindValue(track.albumArtist);
        query.addBindValue(track.composer);
        query.addBindValue(track.genre);
        query.addBindValue(track.bpm);
        query.addBindValue(track.lyrics);
        query.addBindValue(track.replayGainTrackGain);
        query.addBindValue(track.replayGainTrackPeak);
        query.addBindValue(track.replayGainAlbumGain);
        query.addBindValue(track.replayGainAlbumPeak);
        query.addBindValue(track.musicBrainzTrackId);
        query.addBindValue(track.musicBrainzArtistId);
        query.addBindValue(track.musicBrainzAlbumId);
        query.addBindValue(track.musicBrainzAlbumArtistId);
        query.addBindValue(track.musicBrainzReleaseGroupId);
        query.addBindValue(track.musicBrainzWorkId);
        query.addBindValue(track.acoustIdFingerprint);
        query.addBindValue(track.acoustIdId);
        query.addBindValue(track.coverArtPath);
        query.addBindValue(track.coverArtMime);
        query.addBindValue(track.coverArtWidth);
        query.addBindValue(track.coverArtHeight);
        query.addBindValue(track.hasEmbeddedArt);
        query.addBindValue(track.playCount);
        query.addBindValue(track.lastPlayed);
        query.addBindValue(track.skipCount);
        query.addBindValue(track.rating);
        query.addBindValue(now);
        query.addBindValue(now);
    } else {
        // Update existing track
        query.prepare(R"(
            UPDATE tracks SET
                file_hash = ?, file_size = ?, file_mtime = ?,
                title = ?, artist = ?, album = ?, duration = ?, track_number = ?, disc_number = ?, year = ?,
                album_artist = ?, composer = ?, genre = ?, bpm = ?,
                lyrics = ?, replaygain_track_gain = ?, replaygain_track_peak = ?,
                replaygain_album_gain = ?, replaygain_album_peak = ?,
                musicbrainz_trackid = ?, musicbrainz_artistid = ?, musicbrainz_albumid = ?,
                musicbrainz_albumartistid = ?, musicbrainz_releasegroupid = ?, musicbrainz_workid = ?,
                acoustid_fingerprint = ?, acoustid_id = ?,
                cover_art_path = ?, cover_art_mime = ?, cover_art_width = ?, cover_art_height = ?, has_embedded_art = ?,
                date_modified = ?
            WHERE id = ?
        )");

        query.addBindValue(track.fileHash);
        query.addBindValue(track.fileSize);
        query.addBindValue(track.fileMtime);
        query.addBindValue(track.title);
        query.addBindValue(track.artist);
        query.addBindValue(track.album);
        query.addBindValue(track.duration);
        query.addBindValue(track.trackNumber);
        query.addBindValue(track.discNumber);
        query.addBindValue(track.year);
        query.addBindValue(track.albumArtist);
        query.addBindValue(track.composer);
        query.addBindValue(track.genre);
        query.addBindValue(track.bpm);
        query.addBindValue(track.lyrics);
        query.addBindValue(track.replayGainTrackGain);
        query.addBindValue(track.replayGainTrackPeak);
        query.addBindValue(track.replayGainAlbumGain);
        query.addBindValue(track.replayGainAlbumPeak);
        query.addBindValue(track.musicBrainzTrackId);
        query.addBindValue(track.musicBrainzArtistId);
        query.addBindValue(track.musicBrainzAlbumId);
        query.addBindValue(track.musicBrainzAlbumArtistId);
        query.addBindValue(track.musicBrainzReleaseGroupId);
        query.addBindValue(track.musicBrainzWorkId);
        query.addBindValue(track.acoustIdFingerprint);
        query.addBindValue(track.acoustIdId);
        query.addBindValue(track.coverArtPath);
        query.addBindValue(track.coverArtMime);
        query.addBindValue(track.coverArtWidth);
        query.addBindValue(track.coverArtHeight);
        query.addBindValue(track.hasEmbeddedArt);
        query.addBindValue(now);
        query.addBindValue(trackId);
    }

    if (!query.exec()) {
        qWarning() << "Failed to upsert track:" << query.lastError().text();
        return std::nullopt;
    }

    if (isNew) {
        trackId = query.lastInsertId().toLongLong();
        // Emit signal from main thread
        QMetaObject::invokeMethod(this, [this, trackId, track]() {
            emit trackAdded(trackId, m_database->trackToMap(track));
        }, Qt::QueuedConnection);
    } else {
        // Emit signal from main thread
        QMetaObject::invokeMethod(this, [this, trackId, track]() {
            emit trackUpdated(trackId, m_database->trackToMap(track));
        }, Qt::QueuedConnection);
    }

    return trackId;
}

void MediaLibraryScanner::processFile(const QString &filePath, LibraryDatabase::Track &track)
{
    qDebug() << "MediaLibraryScanner::processFile called for" << filePath;
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        qDebug() << "File does not exist or is not a file:" << filePath;
        return;
    }

    // Check extension
    QString suffix = info.suffix().toLower();
    QStringList exts = supportedExtensions();
    // Check with * prefix
    if (!exts.contains("*." + suffix) && !exts.contains(suffix)) {
        qDebug() << "Unsupported extension:" << suffix << "for file:" << filePath;
        return;
    }

    // Extract metadata
    auto meta = m_metadataExtractor.extract(filePath);
    if (!meta.has_value()) {
        qWarning() << "Failed to extract metadata from:" << filePath;
        return;
    }
    qDebug() << "Successfully extracted metadata for" << filePath << "title:" << meta->title;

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

    // Extract and save cover art
    QString mimeType;
    if (auto coverArtData = m_metadataExtractor.extractCoverArt(filePath, &mimeType)) {
        if (m_coverArtProvider) {
            // Save to freedesktop thumbnail cache
            m_coverArtProvider->saveToThumbnailCache(filePath, *coverArtData, mimeType);
            // Set the cover art path to the thumbnail cache path
            track.coverArtPath = m_coverArtProvider->getThumbnailPath(filePath, CoverArtProvider::THUMBNAIL_NORMAL);
            track.coverArtMime = mimeType;
            track.hasEmbeddedArt = true;
        }
    } else {
        // Try local sidecar art (folder.jpg, cover.jpg, etc.)
        if (m_coverArtProvider) {
            auto localArt = m_coverArtProvider->getLocalArt(filePath);
            if (localArt.has_value()) {
                m_coverArtProvider->saveToThumbnailCache(filePath, localArt->data, localArt->mimeType);
                track.coverArtPath = m_coverArtProvider->getThumbnailPath(filePath, CoverArtProvider::THUMBNAIL_NORMAL);
                track.coverArtMime = localArt->mimeType;
                track.hasEmbeddedArt = false;
            }
        }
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