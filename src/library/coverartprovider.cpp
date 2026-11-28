#include "coverartprovider.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QDateTime>
#include <QDebug>
#include <QMimeDatabase>

const QSize CoverArtProvider::THUMBNAIL_NORMAL(128, 128);
const QSize CoverArtProvider::THUMBNAIL_LARGE(256, 256);

CoverArtProvider::CoverArtProvider(QObject *parent)
    : QObject(parent)
{
    m_thumbnailCacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/thumbnails";
    QDir dir(m_thumbnailCacheDir);
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    // Create size subdirectories
    QDir normalDir(m_thumbnailCacheDir + "/normal");
    if (!normalDir.exists()) normalDir.mkpath(".");
    QDir largeDir(m_thumbnailCacheDir + "/large");
    if (!largeDir.exists()) largeDir.mkpath(".");
}

void CoverArtProvider::getCoverArt(const QString &filePath,
                                    const QString &artist,
                                    const QString &album,
                                    const QString &musicBrainzAlbumId,
                                    const ArtCallback &callback)
{
    // Try embedded first
    if (auto result = getEmbeddedArt(filePath)) {
        saveToThumbnailCache(filePath, result->data, result->mimeType);
        callback(result);
        emit coverArtFound(filePath, *result);
        return;
    }

    // Try local sidecar
    if (auto result = getLocalArt(filePath)) {
        saveToThumbnailCache(filePath, result->data, result->mimeType);
        callback(result);
        emit coverArtFound(filePath, *result);
        return;
    }

    // Try freedesktop cache
    if (auto result = getFreedesktopArt(filePath)) {
        callback(result);
        emit coverArtFound(filePath, *result);
        return;
    }

    // Try online lookup if enabled
    if (m_onlineLookupEnabled && !artist.isEmpty() && !album.isEmpty()) {
        getOnlineArt(artist, album, musicBrainzAlbumId);
        // Online lookup is async, callback will be called when done
        // For now, we'll emit a signal when found
        connect(this, &CoverArtProvider::coverArtFound, this, [this, callback, filePath](const QString &foundPath, const ArtResult &result) {
            if (foundPath == filePath) {
                callback(result);
            }
        }, Qt::SingleShotConnection);
        return;
    }

    // Not found
    callback(std::nullopt);
    emit coverArtNotFound(filePath);
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getCoverArtSync(const QString &filePath,
                                                                              const QString &artist,
                                                                              const QString &album,
                                                                              const QString &musicBrainzAlbumId)
{
    // Try embedded first
    if (auto result = getEmbeddedArt(filePath)) {
        saveToThumbnailCache(filePath, result->data, result->mimeType);
        return result;
    }

    // Try local sidecar
    if (auto result = getLocalArt(filePath)) {
        saveToThumbnailCache(filePath, result->data, result->mimeType);
        return result;
    }

    // Try freedesktop cache
    if (auto result = getFreedesktopArt(filePath)) {
        return result;
    }

    // Try online lookup if enabled (blocking - not recommended)
    if (m_onlineLookupEnabled && !artist.isEmpty() && !album.isEmpty()) {
        // Would need synchronous network request - skip for now
    }

    return std::nullopt;
}

bool CoverArtProvider::saveToThumbnailCache(const QString &filePath, const QByteArray &data, const QString &mimeType)
{
    // Save to both normal and large sizes
    QImage image = QImage::fromData(data);
    if (image.isNull()) return false;

    bool ok1 = saveFreedesktopThumbnail(filePath, data, mimeType, THUMBNAIL_NORMAL);
    bool ok2 = true;

    // Create large thumbnail if image is larger
    if (image.width() > THUMBNAIL_LARGE.width() || image.height() > THUMBNAIL_LARGE.height()) {
        QImage large = image.scaled(THUMBNAIL_LARGE, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray largeData;
        QBuffer buffer(&largeData);
        buffer.open(QIODevice::WriteOnly);
        QString format = mimeType == "image/png" ? "PNG" : "JPEG";
        ok2 = large.save(&buffer, format.toUtf8().constData(), 85);
        if (ok2) {
            saveFreedesktopThumbnail(filePath, largeData, mimeType, THUMBNAIL_LARGE);
        }
    }

    return ok1 && ok2;
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getFromThumbnailCache(const QString &filePath, const QSize &size)
{
    return getFreedesktopArt(filePath, size);
}

void CoverArtProvider::clearThumbnailCache(const QString &filePath)
{
    QString hash = computeFileUrlHash(filePath);

    QString normalPath = m_thumbnailCacheDir + "/normal/" + hash + ".png";
    QString largePath = m_thumbnailCacheDir + "/large/" + hash + ".png";

    QFile::remove(normalPath);
    QFile::remove(largePath);

    // Also remove .mtime files if they exist
    QFile::remove(normalPath + ".mtime");
    QFile::remove(largePath + ".mtime");
}

void CoverArtProvider::setOnlineLookupEnabled(bool enabled)
{
    m_onlineLookupEnabled = enabled;
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getEmbeddedArt(const QString &filePath)
{
    // This would use TrackMetadata to extract embedded art
    // For now, return nullopt - the scanner handles this
    Q_UNUSED(filePath);
    return std::nullopt;
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getLocalArt(const QString &filePath)
{
    QFileInfo info(filePath);
    QDir dir = info.absoluteDir();

    static const QStringList artNames = {
        "folder.jpg", "folder.png", "folder.jpeg",
        "cover.jpg", "cover.png", "cover.jpeg",
        "front.jpg", "front.png", "front.jpeg",
        "art.jpg", "art.png", "art.jpeg",
        "album.jpg", "album.png", "album.jpeg"
    };

    for (const QString &name : artNames) {
        QString path = dir.filePath(name);
        if (QFile::exists(path)) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) {
                QByteArray data = file.readAll();
                QMimeDatabase mimeDb;
                QString mime = mimeDb.mimeTypeForFile(path).name();

                ArtResult result;
                result.data = data;
                result.mimeType = mime;
                result.source = "local";
                result.size = QImage::fromData(data).size();
                return result;
            }
        }
    }

    return std::nullopt;
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getFreedesktopArt(const QString &filePath, const QSize &size)
{
    QString hash = computeFileUrlHash(filePath);
    QString sizeDir = (size.width() <= 128) ? "normal" : "large";
    QString thumbPath = m_thumbnailCacheDir + "/" + sizeDir + "/" + hash + ".png";

    if (!QFile::exists(thumbPath)) {
        return std::nullopt;
    }

    QFile file(thumbPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }

    QByteArray data = file.readAll();
    QImage image = QImage::fromData(data);
    if (image.isNull()) {
        return std::nullopt;
    }

    ArtResult result;
    result.data = data;
    result.mimeType = "image/png";
    result.source = "freedesktop";
    result.size = image.size();
    return result;
}

bool CoverArtProvider::saveFreedesktopThumbnail(const QString &filePath, const QByteArray &data, const QString &mimeType, const QSize &size)
{
    QImage image = QImage::fromData(data);
    if (image.isNull()) return false;

    // Scale if needed
    if (image.size() != size) {
        image = image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    QString hash = computeFileUrlHash(filePath);
    QString sizeDir = (size.width() <= 128) ? "normal" : "large";
    QString thumbPath = m_thumbnailCacheDir + "/" + sizeDir + "/" + hash + ".png";

    QFile file(thumbPath);
    if (!file.open(QIODevice::WriteOnly)) return false;

    bool ok = image.save(&file, "PNG");
    file.close();

    if (ok) {
        // Write mtime file for freedesktop spec compliance
        QString mtimePath = thumbPath + ".mtime";
        QFile mtimeFile(mtimePath);
        if (mtimeFile.open(QIODevice::WriteOnly)) {
            QFileInfo info(filePath);
            qint64 mtime = info.lastModified().toMSecsSinceEpoch();
            mtimeFile.write(QByteArray::number(mtime));
            mtimeFile.close();
        }
    }

    return ok;
}

QString CoverArtProvider::getThumbnailPath(const QString &filePath, const QSize &size) const
{
    QString hash = computeFileUrlHash(filePath);
    QString sizeDir = (size.width() <= 128) ? "normal" : "large";
    return m_thumbnailCacheDir + "/" + sizeDir + "/" + hash + ".png";
}

QString CoverArtProvider::computeFileUrlHash(const QString &filePath) const
{
    // freedesktop thumbnail spec: MD5 of file:// URL
    QString url = "file://" + QDir::cleanPath(filePath);
    QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5);
    return hash.toHex();
}

std::optional<CoverArtProvider::ArtResult> CoverArtProvider::getOnlineArt(const QString &artist, const QString &album, const QString &musicBrainzAlbumId)
{
    // MusicBrainz Cover Art Archive
    if (!musicBrainzAlbumId.isEmpty()) {
        QUrl url(QString("https://coverartarchive.org/release/%1/front").arg(musicBrainzAlbumId));
        // Would need async download - emit signal when done
        // For now, return nullopt
    }

    // Could also try Last.fm, iTunes, etc.

    return std::nullopt;
}

void CoverArtProvider::downloadArt(const QUrl &url, const ArtCallback &callback)
{
    QNetworkAccessManager *manager = new QNetworkAccessManager(this);
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Quester/1.0");

    QNetworkReply *reply = manager->get(request);
    connect(reply, &QNetworkReply::finished, this, [reply, callback, manager]() {
        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            QImage image = QImage::fromData(data);
            if (!image.isNull()) {
                ArtResult result;
                result.data = data;
                result.mimeType = QString::fromUtf8(reply->header(QNetworkRequest::ContentTypeHeader).toByteArray());
                result.source = "online";
                result.size = image.size();
                callback(result);
            } else {
                callback(std::nullopt);
            }
        } else {
            callback(std::nullopt);
        }
        reply->deleteLater();
        manager->deleteLater();
    });
}