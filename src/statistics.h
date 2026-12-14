#ifndef STATISTICS_H
#define STATISTICS_H

#include <QObject>
#include <QVariantMap>
#include <QMutex>
#include <QFuture>
#include <QJSValue>
#include <QElapsedTimer>

class QNetworkAccessManager;
class QSqlDatabase;

class StatisticsManager : public QObject
{
    Q_OBJECT
public:
    static constexpr int DEFAULT_LIMIT = 50;
    explicit StatisticsManager(QObject *parent = nullptr);
    ~StatisticsManager() override;

    StatisticsManager(const StatisticsManager&) = delete;
    StatisticsManager& operator=(const StatisticsManager&) = delete;
    StatisticsManager(StatisticsManager&&) = delete;
    StatisticsManager& operator=(StatisticsManager&&) = delete;

    Q_INVOKABLE void setListenBrainzCredentials(const QString &token, const QString &username);
    void logPlay(const QString &artist, const QString &title, const QString &album, const QString &uri, qint64 durationMs);
    void submitPlayingNow(const QString &artist, const QString &title, const QString &album, qint64 durationMs);
    Q_INVOKABLE void validateListenBrainzCredentials();

    Q_INVOKABLE QVariantMap getWeeklyStats();
    Q_INVOKABLE QVariantMap getMonthlyStats();
    Q_INVOKABLE QVariantMap getYearlyStats();
    Q_INVOKABLE QVariantMap getAllTimeStats();
    Q_INVOKABLE QString generateWrappedImage(const QString &period);
    Q_INVOKABLE QList<QString> getMostPlayedUris(int limit = DEFAULT_LIMIT);
    Q_INVOKABLE void fetchExternalActivityData(const QString &period);
    Q_INVOKABLE QString artistImageUrl(const QString &artist);

    // Artist image fetching (TheAudioDB -> Bandcamp, cached under CacheLocation/artist_images)
    Q_INVOKABLE void fetchArtistImage(const QString &artistName, const QJSValue &callback);
    QString getArtistImageCachePath(const QString &artistName) const;

    // Album cover lookup from the cover cache (file:// URL or empty)
    Q_INVOKABLE QString albumArtUrl(const QString &artist, const QString &album);

    // Playlist functions
    Q_INVOKABLE void sendQueueAsPlaylist(const QString &playlistName, const QVariantList &tracks);
    Q_INVOKABLE void savePlaylistToListenBrainz(const QString &playlistName, const QVariantList &tracks);
    Q_INVOKABLE void fetchUserPlaylists();

    // Last.fm scrobbling - public API
    Q_INVOKABLE void setLastfmCredentials(const QString &apiKey, const QString &secret, const QString &sessionKey);
    // Last.fm gates its read methods on the API key owner's Pro subscription, so
    // a user who has one can supply their own key pair and get their history back.
    Q_INVOKABLE void setLastfmApiKeys(const QString &apiKey, const QString &secret);
    // "I approved it in the browser" — checks now instead of waiting for the poll.
    Q_INVOKABLE void completeLastfmAuthNow();
    // No-browser sign-in: auth.getMobileSession exchanges the account password
    // for a session key directly. Kept as the fallback because it is the only
    // path that cannot be blocked by the browser hand-off (or a killed process),
    // and it also returns the username the read methods need.
    Q_INVOKABLE void signInLastfmWithPassword(const QString &username, const QString &password);
    Q_INVOKABLE void validateLastfmCredentials();
    Q_INVOKABLE void startLastfmAuth();
    Q_INVOKABLE void completeLastfmAuth(const QString &token);
    
    // QML properties
    Q_PROPERTY(bool lastfmCredentialsValid READ lastfmCredentialsValid NOTIFY lastfmCredentialsValidChanged)
    Q_PROPERTY(QString lastfmUsername READ lastfmUsername NOTIFY lastfmUsernameChanged)
    Q_PROPERTY(QString lastfmStatusMessage READ lastfmStatusMessage NOTIFY lastfmStatusMessageChanged)
    Q_PROPERTY(QString lastfmPendingToken READ lastfmPendingToken NOTIFY lastfmPendingTokenChanged)
    // Non-empty only when a key the user supplied is in use; the built-in pair is
    // not the kind of thing to pre-fill a settings field with.
    Q_PROPERTY(QString lastfmApiKey READ lastfmApiKey NOTIFY lastfmApiKeysChanged)
    Q_PROPERTY(QString lastfmApiSecret READ lastfmApiSecret NOTIFY lastfmApiKeysChanged)
    Q_PROPERTY(int pendingScrobbles READ pendingScrobbles NOTIFY pendingScrobblesChanged)
    Q_PROPERTY(bool credentialsValid READ credentialsValid NOTIFY credentialsValidChanged)
    Q_PROPERTY(bool playlistSaved READ playlistSaved NOTIFY playlistSavedChanged)
    Q_PROPERTY(QVariantMap externalActivityData READ externalActivityData NOTIFY externalActivityDataChanged)
    Q_PROPERTY(QString listenBrainzUsername READ listenBrainzUsername WRITE setListenBrainzUsername NOTIFY listenBrainzUsernameChanged)
    Q_PROPERTY(QString listenBrainzToken READ listenBrainzToken WRITE setListenBrainzToken NOTIFY listenBrainzTokenChanged)

    // Public accessors
    auto lastfmCredentialsValid() const -> bool { return m_lastfmCredentialsValid; }
    auto lastfmUsername() const -> QString { return m_lastfmUsername; }
    auto lastfmStatusMessage() const -> QString { return m_lastfmStatusMessage; }
    auto lastfmPendingToken() const -> QString { return m_pendingLastfmToken; }
    // Reports the built-in pair as empty: the settings fields ask for a
    // replacement, not for a copy of what is already there.
    auto lastfmApiKey() const -> QString;
    auto lastfmApiSecret() const -> QString;
    auto pendingScrobbles() const -> int { return m_pendingScrobbles; }
    auto credentialsValid() const -> bool { return m_credentialsValid; }
    auto playlistSaved() const -> bool { return m_playlistSaved; }
    auto externalActivityData() const -> QVariantMap { return m_externalActivityData; }
    auto listenBrainzUsername() const -> QString { return m_lbUsername; }
    auto listenBrainzToken() const -> QString { return m_lbToken; }

signals:
    void wrappedGenerated(const QString &path);
    void playLogged();
    void credentialsValidChanged(bool valid);
    void playlistSavedChanged(bool saved);
    void playlistSaved(bool success, const QString &message);
    void playlistsLoaded(const QVariantList &playlists);
    void lastfmCredentialsValidChanged(bool valid);
    void lastfmUsernameChanged();
    void lastfmStatusMessageChanged();
    void lastfmPendingTokenChanged();
    void lastfmApiKeysChanged();
    void pendingScrobblesChanged();
    void lastfmScrobbleError(const QString &message);
    void lastfmScrobbleSuccess(int count);
    void lastfmAuthTokenReceived(const QString &token, const QString &authUrl);
    void lastfmAuthError(const QString &message);
    void externalActivityDataChanged();
    void listenBrainzUsernameChanged();
    void listenBrainzTokenChanged();
    void listenBrainzCredentialsError(const QString &message);

public Q_SLOTS:
    void setListenBrainzUsername(const QString &username) { m_lbUsername = username; emit listenBrainzUsernameChanged(); }
    void setListenBrainzToken(const QString &token) { m_lbToken = token; emit listenBrainzTokenChanged(); }

private:
    void initDb();
    void checkAutomaticWrapped();
    QVariantMap getStatsForPeriod(qint64 startTime);
    QList<int> getActivityGraphData(const QString &period, int &outMax);
    void sendListenBrainzRequest(const QString &listenType, const QVariantMap &payload);
    void setCredentialsValid(bool valid) { 
        if (m_credentialsValid != valid) {
            m_credentialsValid = valid;
            emit credentialsValidChanged(valid);
        }
    }
    void setPlaylistSaved(bool saved) { 
        if (m_playlistSaved != saved) {
            m_playlistSaved = saved;
            emit playlistSavedChanged(saved);
        }
    }

    // Last.fm scrobbling implementation
    void setLastfmCredentialsInternal(const QString &apiKey, const QString &secret, const QString &sessionKey);
    // One line of honest status for the settings page / Wrapped ("Signed in as
    // X", "Last.fm requires Pro for this", "..."). Empty means nothing to say.
    void setLastfmStatus(const QString &message);
    void setPendingLastfmToken(const QString &token);
    // auth.test: confirms the stored session key still works and recovers the
    // username, which the token handshake alone does not survive across restarts.
    void checkLastfmSession();
    // auth.getSession for a token the user was told to approve in a browser, so
    // sign-in finishes itself when they come back instead of needing a press.
    void retryPendingLastfmSession();
    void sendLastfmRequest(const QString &method, const QMap<QString, QString> &params);
    void scrobbleToLastfmInternal(const QString &artist, const QString &title, const QString &album, qint64 timestamp);
    void submitLastfmNowPlayingInternal(const QString &artist, const QString &title, const QString &album);
    QString getLastfmAuthUrl(const QString &token);
    void getLastfmToken();
    void getLastfmSessionKey(const QString &token);
    static QString generateLastfmSignature(const QMap<QString, QString> &params);
    // Last.fm reports API failures as HTTP 4xx with an XML <error code="..">
    // body, so the reply's Qt error alone never says why.
    static int lastfmErrorCode(const QByteArray &body);
    static QString lastfmErrorMessage(const QByteArray &body);
    void handleLastfmApiError(const QString &method, int code, const QString &message);

    // External activity data
    void fetchListenBrainzStats(const QString &period);
    void fetchLastfmStats(const QString &period);
    QVariantMap m_externalActivityData;

    QMutex m_mutex;
    QFuture<void> m_workerFuture;
    QNetworkAccessManager *m_nam;
    
    // ListenBrainz members
    QString m_lbToken;
    QString m_lbUsername;
    bool m_credentialsValid = false;
    bool m_playlistSaved = false;
    
    // Last.fm members
    QString m_lastfmApiKey;
    QString m_lastfmSecret;
    QString m_lastfmSessionKey;
    bool m_lastfmCredentialsValid = false;
    QString m_lastfmUsername;
    QString m_lastfmStatusMessage;
    int m_pendingScrobbles = 0;
    QString m_pendingLastfmToken;
    // Guard for the browser round-trip: how many times auth.getSession has been
    // retried for the current token. Signing in must not poll Last.fm forever.
    int m_lastfmSessionRetries = 0;
    // Now-playing is re-submitted when a stream is re-prepared for the same
    // track (Android's stall recovery); the server does not care, but each
    // re-submit costs a request, so repeats inside a short window are dropped.
    QElapsedTimer m_nowPlayingClock;
    QString m_nowPlayingKey;
};

Q_DECLARE_METATYPE(StatisticsManager*)

#endif // STATISTICS_H
