#include "jellyfinclient.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUuid>
#include <QUrlQuery>

namespace {
constexpr QLatin1String kClientVersion("1.0.0");
constexpr QLatin1String kSettingsGroup("jellyfin");

QString sanitizeHeaderValue(const QString &value)
{
    // Header field values must stay ASCII; device names and product strings
    // routinely contain non-ASCII scripts (Finamp learned this the hard way).
    static const QRegularExpression nonAscii(QStringLiteral("[^\\x00-\\x7F]"));
    QString sanitized = value;
    sanitized.replace(nonAscii, QStringLiteral("_"));
    return sanitized;
}

QString joinUrlPath(const QUrl &base, const QString &path)
{
    QString joined = base.path();
    QString relative = path;
    while (relative.startsWith(QLatin1Char('/'))) {
        relative.remove(0, 1);
    }
    if (!joined.endsWith(QLatin1Char('/'))) {
        joined += QLatin1Char('/');
    }
    return joined + relative;
}
} // namespace

JellyfinClient::JellyfinClient(LibraryDatabase *database, QObject *parent)
    : QObject(parent)
    , m_db(database)
{
    m_network.setTransferTimeout(15000);
    loadSettings();
}

QByteArray JellyfinClient::mediaBrowserHeader(const QString &deviceId, const QString &deviceName,
                                              const QString &version, const QString &token)
{
    QString header = QStringLiteral(
                         "MediaBrowser Client=\"Quester\", Device=\"%1\", DeviceId=\"%2\", Version=\"%3\"")
                         .arg(sanitizeHeaderValue(deviceName), sanitizeHeaderValue(deviceId),
                              sanitizeHeaderValue(version));
    if (!token.isEmpty()) {
        header += QStringLiteral(", Token=\"%1\"").arg(sanitizeHeaderValue(token));
    }
    return header.toUtf8();
}

QUrl JellyfinClient::buildStreamUrl(const QString &serverUrl, const QString &itemId)
{
    QUrl base(serverUrl);
    base.setPath(joinUrlPath(base, QStringLiteral("Audio/") + itemId + QStringLiteral("/stream")));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("Static"), QStringLiteral("true"));
    base.setQuery(query);
    return base;
}

QUrl JellyfinClient::buildImageUrl(const QString &serverUrl, const QString &itemId)
{
    QUrl base(serverUrl);
    base.setPath(joinUrlPath(base, QStringLiteral("Items/") + itemId + QStringLiteral("/Images/Primary")));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("maxWidth"), QStringLiteral("500"));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    base.setQuery(query);
    return base;
}

QVector<JellyfinItem> JellyfinClient::parseItems(const QJsonArray &items)
{
    QVector<JellyfinItem> result;
    result.reserve(items.size());

    for (const auto &value : items) {
        const QJsonObject obj = value.toObject();
        JellyfinItem item;
        item.id = obj.value(QLatin1String("Id")).toString();
        item.name = obj.value(QLatin1String("Name")).toString();
        item.type = obj.value(QLatin1String("Type")).toString();
        item.albumId = obj.value(QLatin1String("AlbumId")).toString();
        item.parentId = obj.value(QLatin1String("ParentId")).toString();
        item.albumName = obj.value(QLatin1String("Album")).toString();
        item.trackNumber = obj.value(QLatin1String("IndexNumber")).toInt();
        item.discNumber = obj.value(QLatin1String("ParentIndexNumber")).toInt();
        item.productionYear = obj.value(QLatin1String("ProductionYear")).toInt();
        item.runTimeTicks = obj.value(QLatin1String("RunTimeTicks")).toVariant().toLongLong();

        const QJsonArray artistItems = obj.value(QLatin1String("ArtistItems")).toArray();
        if (!artistItems.isEmpty()) {
            item.artistName = artistItems.first().toObject().value(QLatin1String("Name")).toString();
        }
        const QJsonArray albumArtists = obj.value(QLatin1String("AlbumArtists")).toArray();
        if (!albumArtists.isEmpty()) {
            item.albumArtistName =
                albumArtists.first().toObject().value(QLatin1String("Name")).toString();
        }
        const QJsonArray genres = obj.value(QLatin1String("Genres")).toArray();
        if (!genres.isEmpty()) {
            item.genre = genres.first().toString();
        }
        item.imageTag = obj.value(QLatin1String("ImageTags"))
                            .toObject()
                            .value(QLatin1String("Primary"))
                            .toString();

        const QJsonObject providers = obj.value(QLatin1String("ProviderIds")).toObject();
        for (auto it = providers.begin(); it != providers.end(); ++it) {
            item.providerIds.insert(it.key(), it.value().toString());
        }

        result.append(item);
    }

    return result;
}

QString JellyfinClient::normalizeKey(const QString &value)
{
    return value.trimmed().toCaseFolded();
}

QNetworkRequest JellyfinClient::createRequest(const QString &path) const
{
    // Paths may carry their own query string (e.g. "…/Items?IncludeItemTypes=…").
    QString pathOnly = path;
    QUrlQuery query;
    const int queryStart = pathOnly.indexOf(QLatin1Char('?'));
    if (queryStart >= 0) {
        query = QUrlQuery(pathOnly.mid(queryStart + 1));
        pathOnly = pathOnly.left(queryStart);
    }

    QUrl url(m_serverUrl);
    url.setPath(joinUrlPath(url, pathOnly));
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("Authorization",
                         mediaBrowserHeader(m_deviceId, m_deviceName, QLatin1String(kClientVersion),
                                            m_token));
    request.setRawHeader("Accept", "application/json");
    return request;
}

bool JellyfinClient::handleReply(QNetworkReply *reply, QJsonDocument *document,
                                 QString *error) const
{
    if (reply->error() != QNetworkReply::NoError) {
        *error = reply->errorString();
        return false;
    }

    // A 200 with an unparseable body must fail loudly — silently treating it
    // as an empty document would make a desynced exchange look like an empty
    // catalog page and sync nothing.
    const QByteArray body = reply->readAll();
    if (body.isEmpty()) {
        *document = QJsonDocument(); // 204-style empty success
        return true;
    }
    *document = QJsonDocument::fromJson(body);
    if (!document->isObject() && !document->isArray()) {
        *error = QStringLiteral("invalid JSON response");
        return false;
    }
    return true;
}

void JellyfinClient::getJson(const QString &path, const JsonCallback &callback)
{
    getJsonImpl(path, callback, true);
}

void JellyfinClient::getJsonImpl(const QString &path, const JsonCallback &callback,
                                 bool allowReauth)
{
    auto *reply = m_network.get(createRequest(path));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, path, callback, allowReauth] {
                const int status =
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

                // Token expired: silently re-authenticate once per request and
                // re-issue it. The bound keeps a broken authenticator (e.g. a
                // captive portal answering 200 without a token) from looping
                // forever.
                if (status == 401 && allowReauth && !m_reauthenticating
                    && !m_password.isEmpty()) {
                    m_reauthenticating = true;
                    authenticateAndThen([this, path, callback](bool authOk,
                                                              const QString &authError) {
                        m_reauthenticating = false;
                        if (authOk) {
                            getJsonImpl(path, callback, false);
                        } else {
                            callback(QJsonDocument(), false, authError);
                        }
                    });
                    reply->deleteLater();
                    return;
                }

                QJsonDocument document;
                QString error;
                const bool ok = handleReply(reply, &document, &error);
                reply->deleteLater();
                callback(document, ok, error);
            });
}

void JellyfinClient::authenticateAndThen(
    std::function<void(bool, const QString &)> continuation)
{
    // Deliberately does NOT bump m_generation: a silent re-authentication
    // refreshes the same session — bumping it would strand every continuation
    // captured before the 401.
    const quint64 generation = m_generation;

    QUrl url(m_serverUrl);
    url.setPath(joinUrlPath(url, QStringLiteral("Users/AuthenticateByName")));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization",
                         mediaBrowserHeader(m_deviceId, m_deviceName, QLatin1String(kClientVersion),
                                            QString()));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject payload;
    payload.insert(QStringLiteral("Username"), m_username);
    payload.insert(QStringLiteral("Pw"), m_password);

    auto *reply = m_network.post(request, QJsonDocument(payload).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, continuation] {
        if (generation != m_generation) {
            reply->deleteLater();
            return;
        }

        bool ok = reply->error() == QNetworkReply::NoError;
        QString error;
        QJsonDocument doc;
        if (ok) {
            doc = QJsonDocument::fromJson(reply->readAll());
            // A 200 without an access token (captive portal, auth-walled
            // proxy) must fail loudly — proceeding with an empty token would
            // put every later request into a 401 loop.
            m_token = doc.object().value(QLatin1String("AccessToken")).toString();
            if (m_token.isEmpty()) {
                ok = false;
                error = QStringLiteral("authentication response missing access token");
            }
        }
        if (ok) {
            m_userId = doc.object()
                           .value(QLatin1String("User"))
                           .toObject()
                           .value(QLatin1String("Id"))
                           .toString();
            m_username = doc.object()
                             .value(QLatin1String("User"))
                             .toObject()
                             .value(QLatin1String("Name"))
                             .toString();
            m_connected = true;
            saveSettings();
            emit connectionChanged();
        } else {
            error = reply->errorString();
        }
            reply->deleteLater();
        continuation(ok, error);
    });
}

void JellyfinClient::connectToServer(const QString &serverUrl, const QString &username,
                                     const QString &password)
{
    m_serverUrl = serverUrl;
    m_username = username;
    m_password = password;
    ++m_generation; // cancel in-flight work from any previous session
    // A cancelled sync leaves syncing true (its callbacks drop silently) —
    // reset so the new session's sync can proceed.
    if (m_syncing) {
        setSyncing(false);
    }
    m_reauthenticating = false;
    authenticateAndThen([this](bool ok, const QString &error) {
        if (ok) {
            syncLibrary();
        } else {
            emit syncFinished(false, error);
        }
    });
}

void JellyfinClient::disconnectFromServer()
{
    // Cancels any in-flight sync: page callbacks check the generation and
    // drop their work.
    ++m_generation;
    if (m_syncing) {
        setSyncing(false);
    }
    m_reauthenticating = false;
    m_token.clear();
    m_userId.clear();
    m_connected = false;
    saveSettings();
    emit connectionChanged();
}

void JellyfinClient::syncLibrary()
{
    if (!m_connected || m_syncing) {
        return;
    }

    setSyncing(true);
    emit syncStarted();

    m_pendingAlbums.clear();
    m_seenItemIds.clear();
    m_albumCovers.clear();
    m_coverCursor = 0;
    m_coversInFlight = 0;
    m_nextStartIndex = 0;
    m_tracksRequested = false;
    m_pageRetries = 0;
    // One O(1)-lookup index for the whole sync instead of a full-table scan
    // per item (a 52k-row library would freeze the GUI per unmatched item).
    if (m_db) {
        m_matchIndex = m_db->buildLocalTrackMatchIndex();
        m_matchIndexValid = true;
    }
    requestAlbumsPage();
}

void JellyfinClient::requestAlbumsPage()
{
    const quint64 generation = m_generation;
    getJson(QStringLiteral("/Users/%1/Items"
                           "?IncludeItemTypes=MusicAlbum&Recursive=true"
                           "&Fields=ProductionYear,Genres,ProviderIds,AlbumArtists"
                           "&Limit=500&StartIndex=%2")
                .arg(m_userId)
                .arg(m_nextStartIndex),
            [this, generation](const QJsonDocument &doc, bool ok, const QString &error) {
                if (generation != m_generation || !m_syncing) {
                    return;
                }
                if (!ok) {
                    finishSync(false, error);
                    return;
                }

                const auto items = parseItems(doc.object().value(QLatin1String("Items")).toArray());
                for (const JellyfinItem &item : items) {
                    m_pendingAlbums.append(item);
                    m_seenItemIds.append(item.id);
                }
                const int total = doc.object().value(QLatin1String("TotalRecordCount")).toInt();
                m_nextStartIndex += items.size();
                emit syncProgress(m_nextStartIndex, qMax(total, m_nextStartIndex));

                if (!items.isEmpty() && m_nextStartIndex < total) {
                    requestAlbumsPage();
                } else {
                    m_coverCursor = 0;
                    fetchNextCovers();
                }
            });
}

QString JellyfinClient::coverCachePath(const QString &albumId) const
{
    const QString cacheDir =
        QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        + QStringLiteral("/jellyfin-covers");
    QDir dir(cacheDir);
    if (!dir.exists()) {
        QDir::root().mkpath(cacheDir);
    }
    return cacheDir + QLatin1Char('/') + albumId;
}

void JellyfinClient::fetchNextCovers()
{
    // Covers are fetched concurrently (bounded) — a full-library sync would
    // take minutes if they were strictly sequential.
    static constexpr int kMaxConcurrentCovers = 6;

    while (m_coversInFlight < kMaxConcurrentCovers && m_coverCursor < m_pendingAlbums.size()) {
        const JellyfinItem album = m_pendingAlbums.at(m_coverCursor);
        ++m_coverCursor;
        if (album.imageTag.isEmpty() || m_albumCovers.contains(album.id)) {
            continue;
        }

        // Failures are non-fatal: a missing cover just leaves the row bare.
        const quint64 generation = m_generation;
        ++m_coversInFlight;
        auto *reply = m_network.get(createRequest(
            QStringLiteral("Items/%1/Images/Primary?maxWidth=500&quality=90").arg(album.id)));
        connect(reply, &QNetworkReply::finished, this, [this, reply, album, generation] {
            --m_coversInFlight;
            if (generation == m_generation && m_syncing
                && reply->error() == QNetworkReply::NoError) {
                const QByteArray bytes = reply->readAll();
                const QString cachePath = coverCachePath(album.id);
                QSaveFile file(cachePath);
                if (file.open(QIODevice::WriteOnly) && file.write(bytes) && file.commit()) {
                    m_albumCovers.insert(album.id, cachePath);
                } else {
                    qWarning() << "Failed to cache Jellyfin cover for album" << album.id;
                }
            }
            reply->deleteLater();
            fetchNextCovers();
        });
    }

    if (m_coversInFlight == 0 && !m_tracksRequested) {
        m_tracksRequested = true;
        m_nextStartIndex = 0;
        requestTracksPage();
    }
}

void JellyfinClient::requestTracksPage()
{
    const quint64 generation = m_generation;
    getJson(QStringLiteral("/Users/%1/Items"
                           "?IncludeItemTypes=Audio&Recursive=true"
                           "&Fields=RunTimeTicks,IndexNumber,ParentIndexNumber,ProductionYear,"
                           "Genres,ProviderIds,Album,AlbumArtists,ArtistItems"
                           "&Limit=500&StartIndex=%2")
                .arg(m_userId)
                .arg(m_nextStartIndex),
            [this, generation](const QJsonDocument &doc, bool ok, const QString &error) {
                if (generation != m_generation || !m_syncing) {
                    return;
                }
                if (!ok) {
                    finishSync(false, error);
                    return;
                }

                const auto items = parseItems(doc.object().value(QLatin1String("Items")).toArray());
                const int total = doc.object().value(QLatin1String("TotalRecordCount")).toInt();
                m_nextStartIndex += items.size();
                emit syncProgress(m_nextStartIndex, qMax(total, m_nextStartIndex));

                // Links stamp jellyfin_id onto local rows — the index built at
                // sync start is stale after the first link.
                if (!m_matchIndexValid && m_db) {
                    m_matchIndex = m_db->buildLocalTrackMatchIndex();
                    m_matchIndexValid = true;
                }

                // Upsert the page as one transaction. If the database is
                // locked (a scan mid-write), re-fetch this page shortly
                // instead of dropping its tracks.
                if (m_db && m_db->transaction()) {
                    for (const JellyfinItem &item : items) {
                        m_seenItemIds.append(item.id);
                        upsertSyncedTrack(item);
                    }
                    if (!m_db->commit()) {
                        qWarning() << "Jellyfin sync: failed to commit tracks page";
                    }
                } else if (++m_pageRetries <= 5) {
                    m_nextStartIndex -= items.size();
                    qWarning() << "Jellyfin sync: tracks page locked, retrying"
                               << m_pageRetries << "/5";
                    QTimer::singleShot(1000, this, [this, generation] {
                        if (generation == m_generation && m_syncing) {
                            requestTracksPage();
                        }
                    });
                    return;
                } else {
                    finishSync(false, QStringLiteral("database is locked — try again after the library scan finishes"));
                    return;
                }

                if (!items.isEmpty() && m_nextStartIndex < total) {
                    requestTracksPage();
                } else {
                    m_db->removeStaleStreamingTracks(m_seenItemIds);
                    m_db->reconcileJellyfinTracks();
                    m_db->notifyLibraryChanged();
                    finishSync(true);
                }
            });
}

void JellyfinClient::upsertSyncedTrack(const JellyfinItem &item)
{
    if (!m_db) {
        return;
    }

    // Mapped rows keep their local (TagLib) metadata untouched — the file is
    // the primary source. Only streaming rows get refreshed.
    const auto existing = m_db->getTrackByJellyfinId(item.id);
    if (existing.has_value() && !existing->filePath.isEmpty()) {
        return;
    }

    if (m_matchIndexValid) {
        const auto localId = m_db->findLocalTrackForJellyfinItemInIndex(
            m_matchIndex, item.name, item.albumName, item.albumArtistName, item.artistName,
            item.trackNumber,
            item.providerIds.value(QStringLiteral("MusicBrainzTrack")).toString());
        if (localId.has_value()) {
            if (m_db->linkJellyfinTrack(*localId, item.id, m_serverUrl)) {
                // The linked row left the match index (it now carries the
                // identity) — rebuild lazily at the next page boundary.
                m_matchIndexValid = false;
            }
            return;
        }
    } else {
        const auto localId = m_db->findLocalTrackForJellyfinItem(
            item.name, item.albumName, item.albumArtistName, item.artistName, item.trackNumber,
            item.providerIds.value(QStringLiteral("MusicBrainzTrack")).toString());
        if (localId.has_value()) {
            m_db->linkJellyfinTrack(*localId, item.id, m_serverUrl);
            return;
        }
    }

    LibraryDatabase::Track track = itemToTrack(item);
    if (existing.has_value()) {
        if (!m_db->updateStreamingTrack(track)) {
            qWarning() << "Jellyfin sync: failed to refresh streaming track" << item.id;
        }
    } else if (!m_db->insertStreamingTrack(track)) {
        qWarning() << "Jellyfin sync: failed to insert streaming track" << item.id
                   << item.name;
    }
}

LibraryDatabase::Track JellyfinClient::itemToTrack(const JellyfinItem &item) const
{
    // Missing JSON fields parse to NULL QStrings, and Qt binds a null QString
    // as SQL NULL — the NOT NULL columns (title/artist/album) need non-null
    // empties.
    const auto nonNull = [](const QString &value) {
        return value.isNull() ? QString(QStringLiteral("")) : value;
    };

    LibraryDatabase::Track track;
    track.jellyfinId = item.id;
    track.jellyfinServer = m_serverUrl;
    track.title = nonNull(item.name);
    track.artist = !item.artistName.isEmpty() ? nonNull(item.artistName)
                                              : nonNull(item.albumArtistName);
    track.album = nonNull(item.albumName);
    track.albumArtist = !item.albumArtistName.isEmpty() ? nonNull(item.albumArtistName)
                                                        : nonNull(item.artistName);
    track.duration = item.runTimeTicks / 10000;
    track.trackNumber = item.trackNumber;
    track.discNumber = item.discNumber;
    track.year = item.productionYear;
    track.genre = nonNull(item.genre);
    track.musicBrainzTrackId =
        nonNull(item.providerIds.value(QStringLiteral("MusicBrainzTrack")).toString());
    track.musicBrainzAlbumId =
        nonNull(item.providerIds.value(QStringLiteral("MusicBrainzAlbum")).toString());
    track.musicBrainzArtistId =
        nonNull(item.providerIds.value(QStringLiteral("MusicBrainzArtist")).toString());
    track.musicBrainzAlbumArtistId =
        nonNull(item.providerIds.value(QStringLiteral("MusicBrainzAlbumArtist")).toString());
    track.musicBrainzReleaseGroupId =
        nonNull(item.providerIds.value(QStringLiteral("MusicBrainzReleaseGroup")).toString());
    track.musicBrainzWorkId = QString(QStringLiteral(""));
    // Cover paths follow the existing convention (file:// URLs — QML Image
    // sources resolve bare paths against the qrc base otherwise).
    const QString coverPath = m_albumCovers.value(item.albumId);
    track.coverArtPath =
        coverPath.isEmpty() ? QString(QStringLiteral("")) : QUrl::fromLocalFile(coverPath).toString();
    return track;
}

void JellyfinClient::finishSync(bool success, const QString &error)
{
    setSyncing(false);
    emit syncFinished(success, error);
}

void JellyfinClient::setSyncing(bool syncing)
{
    if (m_syncing == syncing) {
        return;
    }
    m_syncing = syncing;
    emit syncingChanged();
}

void JellyfinClient::loadSettings()
{
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroup));
    m_serverUrl = settings.value(QStringLiteral("serverUrl")).toString();
    m_username = settings.value(QStringLiteral("username")).toString();
    m_password = settings.value(QStringLiteral("password")).toString();
    m_token = settings.value(QStringLiteral("token")).toString();
    m_userId = settings.value(QStringLiteral("userId")).toString();
    m_deviceId = settings.value(QStringLiteral("deviceId")).toString();
    settings.endGroup();

    if (m_deviceId.isEmpty()) {
        m_deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    m_deviceName = QSysInfo::prettyProductName();

    if (!m_token.isEmpty()) {
        m_connected = true; // restored session; startup sync is scheduled by main()
    }
}

void JellyfinClient::saveSettings() const
{
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroup));
    settings.setValue(QStringLiteral("serverUrl"), m_serverUrl);
    settings.setValue(QStringLiteral("username"), m_username);
    settings.setValue(QStringLiteral("password"), m_password);
    settings.setValue(QStringLiteral("token"), m_token);
    settings.setValue(QStringLiteral("userId"), m_userId);
    settings.setValue(QStringLiteral("deviceId"), m_deviceId);
    settings.endGroup();
}
