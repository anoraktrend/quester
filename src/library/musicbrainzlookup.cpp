#include "musicbrainzlookup.h"
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QTimer>
#include <QDebug>
#include <QUrl>

MusicBrainzLookup::MusicBrainzLookup(QObject *parent)
    : QObject(parent)
{
    m_networkManager = new QNetworkAccessManager(this);
    m_networkManager->setTransferTimeout(10000);

    // Rate limiting timer
    m_rateTimer = new QTimer(this);
    m_rateTimer->setInterval(1000); // 1 second
    connect(m_rateTimer, &QTimer::timeout, this, [this]() {
        if (!m_requestQueue.isEmpty()) {
            auto request = m_requestQueue.dequeue();
            request();
        } else {
            m_rateTimer->stop();
        }
    });
}

void MusicBrainzLookup::setRateLimit(int requestsPerSecond)
{
    m_rateLimit = qMax(1, requestsPerSecond);
    m_rateTimer->setInterval(1000 / m_rateLimit);
}

void MusicBrainzLookup::lookupByMetadata(const QString &artist,
                                          const QString &album,
                                          const QString &title,
                                          int trackNumber,
                                          const LookupCallback &callback)
{
    QStringList queryParts;

    if (!artist.isEmpty()) {
        QString escapedArtist = artist;
        escapedArtist.replace('"', "\\\"");
        queryParts << QString("artist:\"%1\"").arg(escapedArtist);
    }
    if (!album.isEmpty()) {
        QString escapedAlbum = album;
        escapedAlbum.replace('"', "\\\"");
        queryParts << QString("release:\"%1\"").arg(escapedAlbum);
    }
    if (!title.isEmpty()) {
        QString escapedTitle = title;
        escapedTitle.replace('"', "\\\"");
        queryParts << QString("recording:\"%1\"").arg(escapedTitle);
    }
    if (trackNumber > 0) {
        queryParts << QString("tracknumber:%1").arg(trackNumber);
    }

    if (queryParts.isEmpty()) {
        if (callback) callback(std::nullopt);
        return;
    }

    QString query = queryParts.join(" AND ");
    performSearch(query, "recording", [this, callback](const QJsonDocument &doc) {
        parseRecordingResult(doc, callback);
    });
}

void MusicBrainzLookup::lookupByAcoustId(const QString &fingerprint,
                                          int duration,
                                          const LookupCallback &callback)
{
    // AcoustID lookup would use the AcoustID API
    // For now, we'll use MusicBrainz with the fingerprint
    QString query = QString("fingerprint:\"%1\"").arg(fingerprint);
    performSearch(query, "recording", [this, callback](const QJsonDocument &doc) {
        parseRecordingResult(doc, callback);
    });
}

void MusicBrainzLookup::lookupArtist(const QString &name, const ArtistCallback &callback)
{
    QString escapedName = name;
    escapedName.replace('"', "\\\"");
    QString query = QString("artist:\"%1\"").arg(escapedName);
    performSearch(query, "artist", [this, callback](const QJsonDocument &doc) {
        parseArtistResult(doc, callback);
    });
}

void MusicBrainzLookup::lookupReleaseGroup(const QString &artist, const QString &album, const ReleaseGroupCallback &callback)
{
    QStringList queryParts;
    if (!artist.isEmpty()) {
        QString escapedArtist = artist;
        escapedArtist.replace('"', "\\\"");
        queryParts << QString("artist:\"%1\"").arg(escapedArtist);
    }
    if (!album.isEmpty()) {
        QString escapedAlbum = album;
        escapedAlbum.replace('"', "\\\"");
        queryParts << QString("releasegroup:\"%1\"").arg(escapedAlbum);
    }

    if (queryParts.isEmpty()) {
        if (callback) callback({});
        return;
    }

    QString query = queryParts.join(" AND ");
    performSearch(query, "release-group", [this, callback](const QJsonDocument &doc) {
        parseReleaseGroupResult(doc, callback);
    });
}

QString MusicBrainzLookup::getCoverArtUrl(const QString &releaseGroupId, int size) const
{
    if (releaseGroupId.isEmpty()) return QString();

    // Cover Art Archive URL
    // Sizes: 250, 500, 1200, or "large" for original
    QString sizeStr = (size > 0) ? QString::number(size) : "500";
    return QString("https://coverartarchive.org/release-group/%1/front-%2.jpg").arg(releaseGroupId, sizeStr);
}

void MusicBrainzLookup::performSearch(const QString &query, const QString &type, const std::function<void(const QJsonDocument&)> &callback)
{
    auto doRequest = [this, query, type, callback]() {
        QUrl url("https://musicbrainz.org/ws/2/" + type);
        QUrlQuery queryParams;
        queryParams.addQueryItem("query", query);
        queryParams.addQueryItem("fmt", "json");
        queryParams.addQueryItem("limit", "25");
        url.setQuery(queryParams);

        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "Quester/1.0 (https://github.com/yourusername/quester)");
        request.setRawHeader("Accept", "application/json");

        QNetworkReply *reply = m_networkManager->get(request);
        connect(reply, &QNetworkReply::finished, this, [reply, callback]() {
            if (reply->error() == QNetworkReply::NoError) {
                QByteArray data = reply->readAll();
                QJsonDocument doc = QJsonDocument::fromJson(data);
                if (!doc.isNull()) {
                    callback(doc);
                } else {
                    qWarning() << "Failed to parse MusicBrainz JSON response";
                }
            } else {
                qWarning() << "MusicBrainz request failed:" << reply->errorString();
            }
            reply->deleteLater();
        });
    };

    // Rate limiting
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 minInterval = 1000 / m_rateLimit;

    if (now - m_lastRequestTime < minInterval) {
        m_requestQueue.enqueue(doRequest);
        if (!m_rateTimer->isActive()) {
            m_rateTimer->start();
        }
    } else {
        m_lastRequestTime = now;
        doRequest();
    }
}

void MusicBrainzLookup::parseRecordingResult(const QJsonDocument &doc, const LookupCallback &callback)
{
    std::optional<LookupResult> bestMatch;
    int bestScore = -1;

    QJsonObject root = doc.object();
    QJsonArray recordings = root.value("recordings").toArray();

    for (const QJsonValue &val : recordings) {
        QJsonObject rec = val.toObject();
        LookupResult result;

        result.trackId = rec.value("id").toString();
        result.title = rec.value("title").toString();

        // Artist credit
        QJsonArray artistCredits = rec.value("artist-credit").toArray();
        if (!artistCredits.isEmpty()) {
            QJsonObject firstCredit = artistCredits[0].toObject();
            QJsonObject artist = firstCredit.value("artist").toObject();
            result.artist = artist.value("name").toString();
            result.artistId = artist.value("id").toString();
        }

        // Releases
        QJsonArray releases = rec.value("releases").toArray();
        if (!releases.isEmpty()) {
            QJsonObject release = releases[0].toObject();
            result.album = release.value("title").toString();
            result.albumId = release.value("id").toString();

            // Release group
            QJsonObject releaseGroup = release.value("release-group").toObject();
            if (!releaseGroup.isEmpty()) {
                result.releaseGroupId = releaseGroup.value("id").toString();
            }

            // Date
            QString date = release.value("date").toString();
            if (!date.isEmpty()) {
                result.year = date.left(4).toInt();
            }

            // Track number
            QJsonArray media = release.value("media").toArray();
            for (const QJsonValue &mediaVal : media) {
                QJsonObject medium = mediaVal.toObject();
                QJsonArray tracks = medium.value("tracks").toArray();
                for (const QJsonValue &trackVal : tracks) {
                    QJsonObject track = trackVal.toObject();
                    if (track.value("id").toString() == result.trackId) {
                        result.trackNumber = track.value("number").toString().toInt();
                        break;
                    }
                }
                if (result.trackNumber > 0) break;
            }
        }

        // Calculate match score (simple heuristic)
        int score = 0;
        if (!result.trackId.isEmpty()) score += 10;
        if (!result.artistId.isEmpty()) score += 5;
        if (!result.releaseGroupId.isEmpty()) score += 5;
        if (result.year > 0) score += 2;

        if (score > bestScore) {
            bestScore = score;
            bestMatch = result;
        }
    }

    if (bestMatch) {
        // Get cover art URL
        if (!bestMatch->releaseGroupId.isEmpty()) {
            bestMatch->coverArtUrl = getCoverArtUrl(bestMatch->releaseGroupId);
        }
        emit lookupCompleted(*bestMatch);
    } else {
        emit lookupFailed("recording", "No results found");
    }

    if (callback) callback(bestMatch);
}

void MusicBrainzLookup::parseArtistResult(const QJsonDocument &doc, const ArtistCallback &callback)
{
    QVariantList artists;
    QJsonObject root = doc.object();
    QJsonArray artistArray = root.value("artists").toArray();

    for (const QJsonValue &val : artistArray) {
        QJsonObject artist = val.toObject();
        QVariantMap map;
        map["id"] = artist.value("id").toString();
        map["name"] = artist.value("name").toString();
        map["sortName"] = artist.value("sort-name").toString();
        map["type"] = artist.value("type").toString();
        map["gender"] = artist.value("gender").toString();
        map["country"] = artist.value("country").toString();
        map["disambiguation"] = artist.value("disambiguation").toString();
        artists.append(map);
    }

    emit artistLookupCompleted(artists);
    if (callback) callback(artists);
}

void MusicBrainzLookup::parseReleaseGroupResult(const QJsonDocument &doc, const ReleaseGroupCallback &callback)
{
    QVariantList releaseGroups;
    QJsonObject root = doc.object();
    QJsonArray rgArray = root.value("release-groups").toArray();

    for (const QJsonValue &val : rgArray) {
        QJsonObject rg = val.toObject();
        QVariantMap map;
        map["id"] = rg.value("id").toString();
        map["title"] = rg.value("title").toString();
        map["type"] = rg.value("type").toString();
        map["primaryType"] = rg.value("primary-type").toString();
        map["disambiguation"] = rg.value("disambiguation").toString();

        // First release date
        QString date = rg.value("first-release-date").toString();
        if (!date.isEmpty()) {
            map["firstReleaseDate"] = date;
            map["year"] = date.left(4).toInt();
        }

        // Artist credit
        QJsonArray artistCredits = rg.value("artist-credit").toArray();
        if (!artistCredits.isEmpty()) {
            QJsonObject firstCredit = artistCredits[0].toObject();
            QJsonObject artist = firstCredit.value("artist").toObject();
            map["artistId"] = artist.value("id").toString();
            map["artistName"] = artist.value("name").toString();
        }

        // Cover art URL
        map["coverArtUrl"] = getCoverArtUrl(rg.value("id").toString());

        releaseGroups.append(map);
    }

    emit releaseGroupLookupCompleted(releaseGroups);
    if (callback) callback(releaseGroups);
}