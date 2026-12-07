#pragma once

#include <functional>

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include <QVariantMap>
#include <QVector>

#include "librarydatabase.h"

// A Jellyfin item projected from the server's /Users/{userId}/Items payloads.
struct JellyfinItem {
    QString id;
    QString name;
    QString type; // "MusicAlbum" | "Audio"
    QString albumId;
    QString parentId;
    QString albumName;
    QString artistName;
    QString albumArtistName;
    int trackNumber = 0;
    int discNumber = 0;
    int productionYear = 0;
    qint64 runTimeTicks = 0; // 100ns intervals; duration ms = ticks / 10000
    QString genre;           // first genre
    QString imageTag;        // ImageTags.Primary
    QVariantMap providerIds; // MusicBrainzTrack, MusicBrainzAlbum, MusicBrainzArtist,
                             // MusicBrainzAlbumArtist, MusicBrainzReleaseGroup
};

// Client for the Jellyfin REST API (v12-compatible). Credentials ride in the
// MediaBrowser Authorization header — never in api_key query parameters.
class JellyfinClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged)
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncingChanged)
    Q_PROPERTY(QString username READ username NOTIFY connectionChanged)
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY connectionChanged)

public:
    explicit JellyfinClient(LibraryDatabase *database, QObject *parent = nullptr);

    bool connected() const { return m_connected; }
    bool syncing() const { return m_syncing; }
    QString username() const { return m_username; }
    QString serverUrl() const { return m_serverUrl; }

    Q_INVOKABLE void connectToServer(const QString &serverUrl, const QString &username,
                                     const QString &password);
    Q_INVOKABLE void disconnectFromServer();
    Q_INVOKABLE void syncLibrary();

    // Pure builders/parsers — unit-testable without a server.
    static QByteArray mediaBrowserHeader(const QString &deviceId, const QString &deviceName,
                                         const QString &version, const QString &token);
    static QUrl buildStreamUrl(const QString &serverUrl, const QString &itemId);
    static QUrl buildImageUrl(const QString &serverUrl, const QString &itemId);
    static QVector<JellyfinItem> parseItems(const QJsonArray &items);
    static QString normalizeKey(const QString &value);

Q_SIGNALS:
    void connectionChanged();
    void syncingChanged();
    void syncStarted();
    void syncProgress(int done, int total);
    void syncFinished(bool success, const QString &error);

private:
    using JsonCallback = std::function<void(const QJsonDocument &, bool ok, const QString &error)>;

    void authenticateAndThen(std::function<void(bool, const QString &)> continuation);
    bool handleReply(QNetworkReply *reply, QJsonDocument *document, QString *error) const;
    void getJson(const QString &path, const JsonCallback &callback);
    void getJsonImpl(const QString &path, const JsonCallback &callback, bool allowReauth);
    QNetworkRequest createRequest(const QString &path) const;
    void loadSettings();
    void saveSettings() const;
    void setSyncing(bool syncing);
    void finishSync(bool success, const QString &error = QString());

    // Sync engine: albums → covers → tracks, paginated.
    void requestAlbumsPage();
    void fetchNextCovers();
    void requestTracksPage();
    void upsertSyncedTrack(const JellyfinItem &item);
    LibraryDatabase::Track itemToTrack(const JellyfinItem &item) const;
    QString coverCachePath(const QString &albumId) const;

    QNetworkAccessManager m_network;
    LibraryDatabase *m_db = nullptr;
    QString m_serverUrl;
    QString m_username;
    QString m_password;
    QString m_token;
    QString m_userId;
    QString m_deviceId;
    QString m_deviceName;
    bool m_connected = false;
    bool m_syncing = false;
    bool m_reauthenticating = false;
    quint64 m_generation = 0;
    QVector<JellyfinItem> m_pendingAlbums;
    QStringList m_seenItemIds;
    int m_coverCursor = 0;
    int m_coversInFlight = 0;
    int m_nextStartIndex = 0;
    int m_pageRetries = 0;
    bool m_tracksRequested = false;
    bool m_matchIndexValid = false;
    LibraryDatabase::LocalTrackMatchIndex m_matchIndex;
    QHash<QString, QString> m_albumCovers; // albumId → cached cover file path
};
