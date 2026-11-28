#ifndef MUSICBRAINZLOOKUP_H
#define MUSICBRAINZLOOKUP_H

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QVariantList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTimer>
#include <QQueue>
#include <functional>
#include <optional>

class MusicBrainzLookup : public QObject
{
    Q_OBJECT
public:
    explicit MusicBrainzLookup(QObject *parent = nullptr);
    ~MusicBrainzLookup() override = default;

    struct LookupResult {
        QString trackId;           // Recording MBID
        QString artistId;          // Artist MBID
        QString albumId;           // Release group MBID
        QString albumArtistId;     // Release artist MBID
        QString releaseGroupId;    // Release group MBID
        QString workId;            // Work MBID (for classical)
        QString releaseId;         // Specific release MBID
        QString title;
        QString artist;
        QString album;
        QString albumArtist;
        int year = 0;
        int trackNumber = 0;
        int discNumber = 0;
        int trackCount = 0;
        QString coverArtUrl;       // Cover Art Archive URL
    };

    // Lookup by metadata (artist, album, title)
    using LookupCallback = std::function<void(const std::optional<LookupResult>&)>;
    void lookupByMetadata(const QString &artist,
                           const QString &album,
                           const QString &title,
                           int trackNumber = 0,
                           const LookupCallback &callback = nullptr);

    // Lookup by AcoustID fingerprint
    void lookupByAcoustId(const QString &fingerprint,
                           int duration,
                           const LookupCallback &callback = nullptr);

    // Lookup artist by name
    using ArtistCallback = std::function<void(const QVariantList&)>;
    void lookupArtist(const QString &name, const ArtistCallback &callback = nullptr);

    // Lookup release group by artist and album
    using ReleaseGroupCallback = std::function<void(const QVariantList&)>;
    void lookupReleaseGroup(const QString &artist, const QString &album, const ReleaseGroupCallback &callback = nullptr);

    // Get cover art URL for release group
    QString getCoverArtUrl(const QString &releaseGroupId, int size = 256) const;

    // Rate limiting
    void setRateLimit(int requestsPerSecond);

Q_SIGNALS:
    void lookupCompleted(const LookupResult &result);
    void lookupFailed(const QString &query, const QString &error);
    void artistLookupCompleted(const QVariantList &artists);
    void releaseGroupLookupCompleted(const QVariantList &releaseGroups);

private:
    void performSearch(const QString &query, const QString &type, const std::function<void(const QJsonDocument&)> &callback);
    void parseRecordingResult(const QJsonDocument &doc, const LookupCallback &callback);
    void parseArtistResult(const QJsonDocument &doc, const ArtistCallback &callback);
    void parseReleaseGroupResult(const QJsonDocument &doc, const ReleaseGroupCallback &callback);

    QNetworkAccessManager *m_networkManager = nullptr;
    int m_rateLimit = 1; // requests per second
    qint64 m_lastRequestTime = 0;
    QQueue<std::function<void()>> m_requestQueue;
    QTimer *m_rateTimer = nullptr;
};

#endif // MUSICBRAINZLOOKUP_H