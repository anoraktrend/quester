#ifndef COVERARTPROVIDER_H
#define COVERARTPROVIDER_H

#include <QObject>
#include <QString>
#include <QByteArray>
#include <QSize>
#include <QImage>
#include <QBuffer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QFile>
#include <QMimeDatabase>
#include <optional>
#include <functional>

class CoverArtProvider : public QObject
{
    Q_OBJECT
public:
    explicit CoverArtProvider(QObject *parent = nullptr);
    ~CoverArtProvider() override = default;

    struct ArtResult {
        QByteArray data;
        QString mimeType;
        QString source; // "embedded", "local", "freedesktop", "online"
        QSize size;
    };

    // Get cover art for a track (async)
    using ArtCallback = std::function<void(const std::optional<ArtResult>&)>;
    void getCoverArt(const QString &filePath,
                     const QString &artist,
                     const QString &album,
                     const QString &musicBrainzAlbumId,
                     const ArtCallback &callback);

    // Get cover art synchronously (for immediate needs)
    std::optional<ArtResult> getCoverArtSync(const QString &filePath,
                                              const QString &artist,
                                              const QString &album,
                                              const QString &musicBrainzAlbumId);

    // Save cover art to freedesktop thumbnail cache
    bool saveToThumbnailCache(const QString &filePath, const QByteArray &data, const QString &mimeType);

    // Get thumbnail from freedesktop cache
    std::optional<ArtResult> getFromThumbnailCache(const QString &filePath, const QSize &size = QSize(256, 256));

    // Clear thumbnail cache for a file
    void clearThumbnailCache(const QString &filePath);

    // Set online lookup enabled
    void setOnlineLookupEnabled(bool enabled);

    // Get local sidecar art (folder.jpg, cover.jpg, etc.)
    std::optional<ArtResult> getLocalArt(const QString &filePath);

    // Get thumbnail cache path for a file
    QString getThumbnailPath(const QString &filePath, const QSize &size) const;

    // Supported thumbnail sizes
    static const QSize THUMBNAIL_NORMAL;
    static const QSize THUMBNAIL_LARGE;

Q_SIGNALS:
    void coverArtFound(const QString &filePath, const ArtResult &result);
    void coverArtNotFound(const QString &filePath);

private:
    // Embedded art extraction
    std::optional<ArtResult> getEmbeddedArt(const QString &filePath);

    // freedesktop thumbnail cache
    std::optional<ArtResult> getFreedesktopArt(const QString &filePath, const QSize &size = QSize(256, 256));
    bool saveFreedesktopThumbnail(const QString &filePath, const QImage &image, const QSize &size, const QString &format, const QString &ext);
    QString computeFileUrlHash(const QString &filePath) const;

    // Online lookup (MusicBrainz Cover Art Archive, Last.fm, etc.)
    std::optional<ArtResult> getOnlineArt(const QString &artist, const QString &album, const QString &musicBrainzAlbumId);

    // Download helper
    void downloadArt(const QUrl &url, const ArtCallback &callback);

    bool m_onlineLookupEnabled = false;
    QString m_thumbnailCacheDir;
};

#endif // COVERARTPROVIDER_H