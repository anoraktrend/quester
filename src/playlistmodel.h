// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QImage>
#include <QMediaPlayer>
#include <QQmlEngine>
#include <QQueue>
#include <QUrl>
#include <memory>
#include <vector>

class QMediaPlayer;

//! One row of the music library / playlist.
struct Track {
    QUrl url;            //!< file:// URL of the audio file
    QString path;        //!< absolute local path, used as the track's identity
    QString title;       //!< metadata title, falls back to the file name
    QString artist;      //!< metadata artist, falls back to "Unknown Artist"
    QString album;       //!< metadata album, falls back to "Unknown Album"
    qlonglong durationMs = 0;
    QImage cover;        //!< embedded artwork, may be null
    QUrl coverUrl;       //!< image://covers URL, empty until artwork is found
    QUrl artFileUrl;     //!< file:// URL of the cached copy (MPRIS artUrl)
    bool scanned = false;
};

//! Model backing the fast, scrollable music library list view.
//!
//! Tracks are appended synchronously (with file-name fallbacks) and their
//! metadata is then read one-by-one with a hidden QMediaPlayer instance,
//! updating the affected rows in place as results arrive.
class PlaylistModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    //! Number of tracks in the library.
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    //! True while metadata for freshly added tracks is still being read.
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)

public:
    enum Roles {
        UrlRole = Qt::UserRole + 1,
        PathRole,
        TitleRole,
        ArtistRole,
        AlbumRole,
        DurationRole,
        DurationTextRole,
        CoverUrlRole,
    };
    Q_ENUM(Roles)

    explicit PlaylistModel(QObject *parent = nullptr);
    ~PlaylistModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    bool scanning() const;

    //! Adds individual audio files and starts reading their metadata.
    Q_INVOKABLE void addFiles(const QList<QUrl> &urls);
    //! Recursively adds every supported audio file below \p folder.
    Q_INVOKABLE void addFolder(const QUrl &folder);
    //! Adds everything found in the user's XDG music directory.
    Q_INVOKABLE void scanDefaultMusicLocation();
    //! Removes the track at \p row from the library.
    Q_INVOKABLE void removeRow(int row);
    //! Removes every track from the library.
    Q_INVOKABLE void clear();

    //! Local paths of all tracks (for session persistence).
    Q_INVOKABLE QStringList paths() const;
    //! Row of the track with the given local path, or -1.
    Q_INVOKABLE int rowForPath(const QString &path) const;
    Q_INVOKABLE QStringList titles() const;
    Q_INVOKABLE QStringList artists() const;
    Q_INVOKABLE QStringList albums() const;
    Q_INVOKABLE QList<qlonglong> durationsMs() const;
    //! Returns all tracks as QVariantMaps for database storage.
    Q_INVOKABLE QVariantList getAllTracks() const;
    //! Restores tracks with already-known metadata; files that still exist
    //! are inserted without queuing them for scanning, so large libraries
    //! reappear instantly. Missing files are skipped.
    Q_INVOKABLE void restoreSession(const QStringList &paths, const QStringList &titles,
                                    const QStringList &artists, const QStringList &albums,
                                    const QList<qlonglong> &durationsMs);

    //! Used by CoverArtProvider; returns the embedded artwork of \p path.
    QImage coverFor(const QString &path) const;
    //! Cover image:// URL of the track at \p row (empty when none).
    Q_INVOKABLE QUrl coverUrlFor(int row) const;
    //! Stable identity of the album at \p row (artist + album).
    Q_INVOKABLE QString albumKeyFor(int row) const;

    //! Returns a list of albums in queue order, each with their first track row.
    //! Each entry is an object: { "albumKey", "album", "artist", "coverUrl", "firstTrackRow" }
    Q_INVOKABLE QVariantList albumQueue() const;
    //! Used by AudioEngine and the MPRIS service; may return nullptr.
    const Track *trackAt(int row) const;

    //! Formats a duration in milliseconds as "m:ss" or "h:mm:ss".
    static QString formatDuration(qlonglong durationMs);

Q_SIGNALS:
    void countChanged();
    void scanningChanged();

private:
    void enqueue(const QList<QUrl> &urls);
    void insertTracks(const QList<Track *> &tracks);
    void pumpScanQueue();
    void finishScan(Track *track);
    void notifyTrackUpdated(Track *track, const QList<int> &roles);
    void setScanning(bool scanning);
    QUrl writeCoverCache(const QString &path, const QImage &image) const;
    int rowForTrack(const Track *track) const;
    static bool isSupportedSuffix(const QString &path);
    static QStringList supportedSuffixes();
    static QString coverCacheFileFor(const QString &path);

    std::vector<std::unique_ptr<Track>> m_tracks;
    QHash<QString, Track *> m_byPath;
    QQueue<Track *> m_scanQueue;
    QMediaPlayer *m_scanner = nullptr;
    Track *m_active = nullptr;
    bool m_scanning = false;
};
