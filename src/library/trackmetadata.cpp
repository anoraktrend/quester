#include "trackmetadata.h"
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QDebug>
#include <QMimeDatabase>
#include <QDateTime>
#include <QRegularExpression>
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>

TrackMetadata::TrackMetadata(QObject *parent)
    : QObject(parent)
{
}

std::optional<TrackMetadata::Metadata> TrackMetadata::extract(const QString &filePath) const
{
    auto meta = extractWithTagLib(filePath);
    if (meta.has_value()) {
        return meta;
    }

    qWarning() << "Failed to extract metadata from:" << filePath;
    return std::nullopt;
}

std::optional<TrackMetadata::Metadata> TrackMetadata::extractWithTagLib(const QString &filePath) const
{
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return std::nullopt;
    }

    Metadata meta;
    TagLib::FileRef fileRef(filePath.toUtf8().constData());

    if (fileRef.isNull() || !fileRef.tag()) {
        return std::nullopt;
    }

    TagLib::Tag *tag = fileRef.tag();
    TagLib::AudioProperties *props = fileRef.audioProperties();

    // Basic tags (common across all formats)
    meta.title = QString::fromUtf8(tag->title().toCString(true));
    meta.artist = QString::fromUtf8(tag->artist().toCString(true));
    meta.album = QString::fromUtf8(tag->album().toCString(true));
    meta.comment = QString::fromUtf8(tag->comment().toCString(true));
    meta.year = tag->year();
    meta.trackNumber = tag->track();
    meta.genre = QString::fromUtf8(tag->genre().toCString(true));

    if (props) {
        meta.duration = props->lengthInMilliseconds();
        meta.bpm = 0;
    }

    // Try to get album artist from common locations
    // This is a simplified version - format-specific extraction would need more work
    meta.albumArtist = meta.artist;

    return meta;
}

std::optional<QByteArray> TrackMetadata::extractCoverArt(const QString &filePath, QString *mimeType) const
{
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return std::nullopt;
    }

    TagLib::FileRef fileRef(filePath.toUtf8().constData());
    if (fileRef.isNull()) {
        return std::nullopt;
    }

    TagLib::Tag *tag = fileRef.tag();
    if (!tag) return std::nullopt;

    // Try to get cover art from the tag (if supported by the file format)
    // Note: This is a simplified version - full format-specific extraction would be more complex
    Q_UNUSED(tag);
    Q_UNUSED(mimeType);
    return std::nullopt;
}

QByteArray TrackMetadata::computeFileHash(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }

    QCryptographicHash hash(QCryptographicHash::Blake2b_256);
    constexpr qint64 bufferSize = 64 * 1024;
    QByteArray buffer;

    qint64 fileSize = file.size();

    // First chunk
    buffer = file.read(qMin(bufferSize, fileSize));
    hash.addData(buffer);

    // Last chunk (if file > 128KB)
    if (fileSize > bufferSize * 2) {
        file.seek(fileSize - bufferSize);
        buffer = file.read(bufferSize);
        hash.addData(buffer);
    }

    // Add file size
    hash.addData(QByteArray::number(fileSize));

    return hash.result();
}

QStringList TrackMetadata::supportedMimeTypes()
{
    return {
        "audio/mpeg",
        "audio/flac",
        "audio/ogg",
        "audio/opus",
        "audio/mp4",
        "audio/x-m4a",
        "audio/x-ape",
        "audio/x-wavpack",
        "audio/wav",
        "audio/x-wav"
    };
}

bool TrackMetadata::isSupported(const QString &filePath)
{
    QFileInfo info(filePath);
    QString suffix = info.suffix().toLower();

    static const QStringList supported = {
        "mp3", "mp2", "mp1",
        "flac",
        "ogg", "oga", "opus",
        "m4a", "mp4", "aac",
        "ape",
        "wv",
        "wav"
    };

    return supported.contains(suffix);
}

// Placeholder implementations for format-specific methods (not used in simplified version)
void TrackMetadata::extractId3v2(TagLib::ID3v2::Tag *, Metadata &) const {}
void TrackMetadata::extractXiphComment(TagLib::Ogg::XiphComment *, Metadata &) const {}
void TrackMetadata::extractFlac(TagLib::FLAC::File *, Metadata &) const {}
void TrackMetadata::extractMp4(TagLib::MP4::File *, Metadata &) const {}
void TrackMetadata::extractApe(TagLib::APE::File *, Metadata &) const {}
void TrackMetadata::extractVorbis(TagLib::Vorbis::File *, Metadata &) const {}

std::optional<QByteArray> TrackMetadata::extractCoverArtId3v2(TagLib::ID3v2::Tag *, QString *) const { return std::nullopt; }
std::optional<QByteArray> TrackMetadata::extractCoverArtFlac(TagLib::FLAC::File *, QString *) const { return std::nullopt; }
std::optional<QByteArray> TrackMetadata::extractCoverArtMp4(TagLib::MP4::File *, QString *) const { return std::nullopt; }
std::optional<QByteArray> TrackMetadata::extractCoverArtVorbis(TagLib::Vorbis::File *, QString *) const { return std::nullopt; }

QString TrackMetadata::getFrameText(TagLib::ID3v2::Tag *, const char *) { return QString(); }
QString TrackMetadata::getXiphField(TagLib::Ogg::XiphComment *, const char *) { return QString(); }
int TrackMetadata::getXiphInt(TagLib::Ogg::XiphComment *, const char *) { return 0; }
double TrackMetadata::parseReplayGain(const QString &value)
{
    QString cleaned = value.trimmed();
    cleaned.remove(QRegularExpression("[^0-9.\\-+]"));
    return cleaned.toDouble();
}