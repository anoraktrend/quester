#include "jellyfinclient.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QSslConfiguration>
#include <QSysInfo>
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
    if (!joined.endsWith(QLatin1Char('/'))) {
        joined += QLatin1Char('/');
    }
    return joined + path;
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
    QUrl url(m_serverUrl);
    url.setPath(joinUrlPath(url, path));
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
    const bool ok = reply->error() == QNetworkReply::NoError;
    if (ok) {
        *document = QJsonDocument::fromJson(reply->readAll());
        return true;
    }
    *error = reply->errorString();
    return false;
}

void JellyfinClient::getJson(const QString &path, const JsonCallback &callback)
{
    auto *reply = m_network.get(createRequest(path));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path, callback] {
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        // Token expired: silently re-authenticate once and re-issue the request.
        if (status == 401 && !m_reauthenticating && !m_password.isEmpty()) {
            m_reauthenticating = true;
            authenticateAndThen([this, path, callback](bool authOk, const QString &authError) {
                m_reauthenticating = false;
                if (authOk) {
                    getJson(path, callback);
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
    const quint64 generation = ++m_generation;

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
        if (ok) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            m_token = doc.object().value(QLatin1String("AccessToken")).toString();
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

    // Skeleton pass: verify the session works against the server. The sync
    // engine (albums → covers → tracks) slots in between here and finishSync.
    const quint64 generation = m_generation;
    getJson(QStringLiteral("UserViews"),
            [this, generation](const QJsonDocument &doc, bool ok, const QString &error) {
                if (generation != m_generation || !m_syncing) {
                    return;
                }
                Q_UNUSED(doc);
                finishSync(ok, error);
            });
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
