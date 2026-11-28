// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "playlistmodel.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMediaMetaData>
#include <QStandardPaths>
#include <QTimer>

#include <KLocalizedString>

PlaylistModel::PlaylistModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_scanner(new QMediaPlayer(this))
{
    // The scanner never plays: it only loads files one at a time so their
    // QMediaMetaData can be read, then moves on to the next queued track.
    connect(m_scanner, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (!m_active) {
            return;
        }
        switch (status) {
        case QMediaPlayer::LoadedMedia:
        case QMediaPlayer::InvalidMedia:
        case QMediaPlayer::EndOfMedia:
            finishScan(m_active);
            break;
        default:
            break;
        }
    });
    connect(m_scanner, &QMediaPlayer::durationChanged, this, [this](qlonglong duration) {
        // Some formats report the duration slightly after LoadedMedia; update
        // the row that is currently being scanned when it arrives.
        if (m_active && duration > 0 && m_active->durationMs != duration) {
            m_active->durationMs = duration;
            notifyTrackUpdated(m_active, {DurationRole, DurationTextRole});
        }
    });
}

PlaylistModel::~PlaylistModel() = default;

int PlaylistModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tracks.size());
}

QVariant PlaylistModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, QAbstractItemModel::CheckIndexOption::ParentIsInvalid | QAbstractItemModel::CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Track &track = *m_tracks.at(static_cast<qsizetype>(index.row()));
    switch (role) {
    case UrlRole:
        return track.url;
    case PathRole:
        return track.path;
    case TitleRole:
        return track.title;
    case ArtistRole:
        return track.artist;
    case AlbumRole:
        return track.album;
    case DurationRole:
        return track.durationMs;
    case DurationTextRole:
        return formatDuration(track.durationMs);
    case CoverUrlRole:
        return track.coverUrl;
    }
    return {};
}

QHash<int, QByteArray> PlaylistModel::roleNames() const
{
    return {
        {UrlRole, "url"},
        {PathRole, "path"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {AlbumRole, "album"},
        {DurationRole, "duration"},
        {DurationTextRole, "durationText"},
        {CoverUrlRole, "coverUrl"},
    };
}

int PlaylistModel::count() const
{
    return static_cast<int>(m_tracks.size());
}

bool PlaylistModel::scanning() const
{
    return m_scanning;
}

void PlaylistModel::addFiles(const QList<QUrl> &urls)
{
    QList<QUrl> supported;
    supported.reserve(urls.size());
    for (const QUrl &url : urls) {
        if (url.isLocalFile() && isSupportedSuffix(url.toLocalFile())) {
            supported << url;
        } else {
            qWarning() << "Skipping unsupported file:" << url;
        }
    }
    enqueue(supported);
}

void PlaylistModel::addFolder(const QUrl &folder)
{
    if (!folder.isLocalFile()) {
        qWarning() << "Only local folders are supported:" << folder;
        return;
    }
    const QString directory = folder.toLocalFile();
    if (!QFileInfo::exists(directory)) {
        qWarning() << "Folder does not exist:" << directory;
        return;
    }

    QStringList nameFilters;
    const QStringList suffixes = supportedSuffixes();
    nameFilters.reserve(suffixes.size());
    for (const QString &suffix : suffixes) {
        nameFilters << QStringLiteral("*.") + suffix;
    }

    QStringList paths;
    QDirIterator it(directory, nameFilters, QDir::Files | QDir::Readable,
                    QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
    while (it.hasNext()) {
        paths << it.next();
    }
    if (paths.isEmpty()) {
        return;
    }

    QCollator collator;
    collator.setNumericMode(true);
    std::sort(paths.begin(), paths.end(),
              [&collator](const QString &a, const QString &b) { return collator.compare(a, b) < 0; });

    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const QString &path : std::as_const(paths)) {
        urls << QUrl::fromLocalFile(path);
    }
    enqueue(urls);
}

void PlaylistModel::scanDefaultMusicLocation()
{
    const QString musicDir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (musicDir.isEmpty() || !QFileInfo::exists(musicDir)) {
        qWarning() << "No usable music directory found:" << musicDir;
        return;
    }
    addFolder(QUrl::fromLocalFile(musicDir));
}

void PlaylistModel::removeRow(int row)
{
    if (row < 0 || row >= static_cast<int>(m_tracks.size())) {
        return;
    }
    Track *track = m_tracks.at(static_cast<qsizetype>(row)).get();
    m_scanQueue.removeOne(track);
    if (m_active == track) {
        m_active = nullptr;
        m_scanner->setSource(QUrl());
        QTimer::singleShot(0, this, &PlaylistModel::pumpScanQueue);
    }

    const QString path = track->path;
    m_byPath.remove(path);
    beginRemoveRows(QModelIndex(), row, row);
    m_tracks.erase(m_tracks.begin() + static_cast<std::ptrdiff_t>(row));
    endRemoveRows();
}

void PlaylistModel::clear()
{
    if (m_tracks.empty() && m_scanQueue.isEmpty() && !m_active) {
        return;
    }
    m_active = nullptr;
    m_scanQueue.clear();
    m_scanner->setSource(QUrl());
    beginResetModel();
    m_tracks.clear();
    m_byPath.clear();
    endResetModel();
    setScanning(false);
}

QImage PlaylistModel::coverFor(const QString &path) const
{
    const Track *track = m_byPath.value(path, nullptr);
    if (!track) {
        return QImage();
    }
    if (!track->cover.isNull()) {
        return track->cover;
    }
    // Restored sessions keep covers on disk only; load on demand.
    if (!track->artFileUrl.isEmpty()) {
        return QImage(track->artFileUrl.toLocalFile());
    }
    return QImage();
}

QUrl PlaylistModel::coverUrlFor(int row) const
{
    const Track *track = trackAt(row);
    return track ? track->coverUrl : QUrl();
}

QString PlaylistModel::albumKeyFor(int row) const
{
    const Track *track = trackAt(row);
    if (!track) {
        return QString();
    }
    return track->artist + QLatin1Char('\x1F') + track->album;
}

QVariantList PlaylistModel::albumQueue() const
{
    QVariantList result;
    QSet<QString> seen;
    for (int row = 0; row < count(); ++row) {
        const Track *track = trackAt(row);
        if (!track) continue;
        const QString key = track->artist + QLatin1Char('\x1F') + track->album;
        if (seen.contains(key)) continue;
        seen.insert(key);
        QVariantMap entry;
        entry[QStringLiteral("albumKey")] = key;
        entry[QStringLiteral("album")] = track->album;
        entry[QStringLiteral("artist")] = track->artist;
        entry[QStringLiteral("coverUrl")] = track->coverUrl;
        entry[QStringLiteral("firstTrackRow")] = row;
        result.append(entry);
    }
    return result;
}

QStringList PlaylistModel::paths() const
{
    QStringList result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        result << track->path;
    }
    return result;
}

int PlaylistModel::rowForPath(const QString &path) const
{
    return rowForTrack(m_byPath.value(path, nullptr));
}

QStringList PlaylistModel::titles() const
{
    QStringList result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        result << track->title;
    }
    return result;
}

QStringList PlaylistModel::artists() const
{
    QStringList result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        result << track->artist;
    }
    return result;
}

QStringList PlaylistModel::albums() const
{
    QStringList result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        result << track->album;
    }
    return result;
}

QList<qlonglong> PlaylistModel::durationsMs() const
{
    QList<qlonglong> result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        result << track->durationMs;
    }
    return result;
}

QVariantList PlaylistModel::getAllTracks() const
{
    QVariantList result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const auto &track : m_tracks) {
        QVariantMap trackMap;
        trackMap["path"] = track->path;
        trackMap["title"] = track->title;
        trackMap["artist"] = track->artist;
        trackMap["album"] = track->album;
        trackMap["duration_ms"] = track->durationMs;
        trackMap["cover_url"] = track->coverUrl.toString();
        trackMap["art_file_url"] = track->artFileUrl.toString();
        result.append(trackMap);
    }
    return result;
}

void PlaylistModel::restoreSession(const QStringList &paths, const QStringList &titles,
                                   const QStringList &artists, const QStringList &albums,
                                   const QList<qlonglong> &durationsMs)
{
    const bool haveMetadata = !titles.isEmpty();
    QList<Track *> tracks;
    tracks.reserve(paths.size());
    for (qsizetype i = 0; i < paths.size(); ++i) {
        const QString &path = paths.at(i);
        if (!QFileInfo::exists(path) || m_byPath.contains(path)) {
            continue;
        }
        auto *track = new Track;
        track->url = QUrl::fromLocalFile(path);
        track->path = path;
        track->title = haveMetadata && i < titles.size() && !titles.at(i).isEmpty()
            ? titles.at(i) : QFileInfo(path).completeBaseName();
        track->artist = haveMetadata && i < artists.size() && !artists.at(i).isEmpty()
            ? artists.at(i) : i18n("Unknown Artist");
        track->album = haveMetadata && i < albums.size() && !albums.at(i).isEmpty()
            ? albums.at(i) : i18n("Unknown Album");
        track->durationMs = i < durationsMs.size() ? qMax<qlonglong>(0, durationsMs.at(i)) : 0;
        // Metadata from our own cache is final; legacy restores (paths only)
        // queue for a one-time metadata scan instead.
        track->scanned = haveMetadata;

        // Reattach cached cover art without loading the images into memory;
        // CoverArtProvider loads them from disk when a delegate asks.
        const QString cacheFile = coverCacheFileFor(path);
        if (QFileInfo::exists(cacheFile)) {
            track->artFileUrl = QUrl::fromLocalFile(cacheFile);
            track->coverUrl = QUrl(QStringLiteral("image://covers/")
                                   + QString::fromUtf8(QUrl::toPercentEncoding(path)));
        }
        tracks << track;
    }
    insertTracks(tracks);
}

const Track *PlaylistModel::trackAt(int row) const
{
    if (row < 0 || row >= static_cast<int>(m_tracks.size())) {
        return nullptr;
    }
    return m_tracks.at(static_cast<qsizetype>(row)).get();
}

QString PlaylistModel::formatDuration(qlonglong durationMs)
{
    if (durationMs <= 0) {
        return QStringLiteral("--:--");
    }
    const qlonglong totalSeconds = durationMs / 1000;
    const qlonglong hours = totalSeconds / 3600;
    const qlonglong minutes = (totalSeconds % 3600) / 60;
    const qlonglong seconds = totalSeconds % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
}

bool PlaylistModel::isSupportedSuffix(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return supportedSuffixes().contains(suffix);
}

QStringList PlaylistModel::supportedSuffixes()
{
    return {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
            QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("wav"),
            QStringLiteral("m4a")};
}

void PlaylistModel::enqueue(const QList<QUrl> &urls)
{
    bool added = false;
    for (const QUrl &url : urls) {
        if (!url.isLocalFile()) {
            continue;
        }
        const QString path = url.toLocalFile();
        if (m_byPath.contains(path)) {
            continue;
        }

        auto *track = new Track;
        track->url = url;
        track->path = path;
        track->title = QFileInfo(path).completeBaseName();
        track->artist = i18n("Unknown Artist");
        track->album = i18n("Unknown Album");
        insertTracks({track});
        added = true;
    }
    if (!added) {
        return;
    }
    setScanning(true);
    pumpScanQueue();
}

void PlaylistModel::insertTracks(const QList<Track *> &tracks)
{
    if (tracks.isEmpty()) {
        return;
    }
    bool queuedScans = false;
    const int firstRow = static_cast<int>(m_tracks.size());
    beginInsertRows(QModelIndex(), firstRow, firstRow + static_cast<int>(tracks.size()) - 1);
    for (Track *track : tracks) {
        m_byPath.insert(track->path, track);
        m_tracks.push_back(std::unique_ptr<Track>(track));
        if (!track->scanned) {
            m_scanQueue.enqueue(track);
            queuedScans = true;
        }
    }
    endInsertRows();
    if (queuedScans) {
        setScanning(true);
        pumpScanQueue();
    }
}

void PlaylistModel::pumpScanQueue()
{
    if (m_active) {
        return; // already scanning
    }
    if (m_scanQueue.isEmpty()) {
        setScanning(false);
        return;
    }
    m_active = m_scanQueue.dequeue();
    m_scanner->setSource(m_active->url);
}

void PlaylistModel::finishScan(Track *track)
{
    m_active = nullptr;

    const QMediaMetaData metaData = m_scanner->metaData();
    const QString title = metaData.stringValue(QMediaMetaData::Title);
    if (!title.isEmpty()) {
        track->title = title;
    }
    // Qt's QMediaMetaData has no plain "Artist" key: prefer the contributing
    // artist and fall back to the album artist.
    QString artist = metaData.stringValue(QMediaMetaData::ContributingArtist);
    if (artist.isEmpty()) {
        artist = metaData.stringValue(QMediaMetaData::AlbumArtist);
    }
    if (!artist.isEmpty()) {
        track->artist = artist;
    }
    const QString album = metaData.stringValue(QMediaMetaData::AlbumTitle);
    if (!album.isEmpty()) {
        track->album = album;
    }
    if (track->durationMs <= 0) {
        track->durationMs = qMax<qlonglong>(0, m_scanner->duration());
    }

    const QImage cover = metaData.value(QMediaMetaData::CoverArtImage).value<QImage>();
    if (!cover.isNull()) {
        QImage scaled = cover;
        if (scaled.width() > 512 || scaled.height() > 512) {
            scaled = scaled.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        track->cover = scaled;
        track->coverUrl = QUrl(QStringLiteral("image://covers/")
                               + QString::fromUtf8(QUrl::toPercentEncoding(track->path)));
        track->artFileUrl = writeCoverCache(track->path, scaled);
    }

    track->scanned = true;
    notifyTrackUpdated(track,
                       {TitleRole, ArtistRole, AlbumRole, DurationRole, DurationTextRole, CoverUrlRole});
    QTimer::singleShot(0, this, &PlaylistModel::pumpScanQueue);
}

void PlaylistModel::notifyTrackUpdated(Track *track, const QList<int> &roles)
{
    const int row = rowForTrack(track);
    if (row < 0) {
        return;
    }
    const QModelIndex modelIndex = index(row, 0);
    Q_EMIT dataChanged(modelIndex, modelIndex, roles);
}

void PlaylistModel::setScanning(bool scanning)
{
    if (m_scanning == scanning) {
        return;
    }
    m_scanning = scanning;
    Q_EMIT scanningChanged();
}

QString PlaylistModel::coverCacheFileFor(const QString &path)
{
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/covers");
    const QString hash = QString::fromUtf8(
        QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex());
    return cacheDir + QLatin1Char('/') + hash + QStringLiteral(".png");
}

QUrl PlaylistModel::writeCoverCache(const QString &path, const QImage &image) const
{
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/covers");
    if (!QDir().mkpath(cacheDir)) {
        return {};
    }
    const QString file = coverCacheFileFor(path);
    if (!QFileInfo::exists(file) && !image.save(file, "PNG")) {
        return {};
    }
    return QUrl::fromLocalFile(file);
}

int PlaylistModel::rowForTrack(const Track *track) const
{
    for (std::size_t i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks.at(i).get() == track) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

#include "moc_playlistmodel.cpp"
