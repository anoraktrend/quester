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
#include <taglib/tpropertymap.h>
#include <taglib/vorbisfile.h>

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

    const TagLib::StringList discNumbers = fileRef.properties().value("DISCNUMBER");
    if (!discNumbers.isEmpty()) {
        const QString value = QString::fromUtf8(discNumbers.front().toCString(true));
        const QRegularExpressionMatch match = QRegularExpression(R"(^\s*(\d+))").match(value);
        if (match.hasMatch())
            meta.discNumber = match.captured(1).toInt();
    }

    if (props) {
        meta.duration = props->lengthInMilliseconds();
        meta.bpm = 0;
    }

    // Try to get album artist from common locations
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
    if (fileRef.isNull() || !fileRef.tag()) {
        return std::nullopt;
    }

    TagLib::Tag *tag = fileRef.tag();

    // Try format-specific extraction based on file extension
    QString suffix = info.suffix().toLower();
    std::optional<QByteArray> result;

    if (suffix == "mp3" || suffix == "mp2" || suffix == "mp1") {
        // ID3v2 tags need to be cast from TagLib::Tag*
        auto *id3v2Tag = dynamic_cast<TagLib::ID3v2::Tag*>(fileRef.tag());
        if (id3v2Tag) result = extractCoverArtId3v2(id3v2Tag, mimeType);
    } else if (suffix == "flac") {
        auto *flacFile = dynamic_cast<TagLib::FLAC::File*>(fileRef.file());
        if (flacFile) result = extractCoverArtFlac(flacFile, mimeType);
    } else if (suffix == "m4a" || suffix == "mp4" || suffix == "aac") {
        auto *mp4File = dynamic_cast<TagLib::MP4::File*>(fileRef.file());
        if (mp4File) result = extractCoverArtMp4(mp4File, mimeType);
    } else if (suffix == "ogg" || suffix == "oga" || suffix == "opus") {
        auto *vorbisFile = dynamic_cast<TagLib::Vorbis::File*>(fileRef.file());
        if (vorbisFile) result = extractCoverArtVorbis(vorbisFile, mimeType);
    }

    return result;
}

std::optional<QByteArray> TrackMetadata::extractCoverArtId3v2(TagLib::ID3v2::Tag *tag, QString *mimeType) const
{
    if (!tag) return std::nullopt;

    // Look for APIC (Attached Picture) frames
    TagLib::ID3v2::FrameList frames = tag->frameList("APIC");
    for (const auto *frame : frames) {
        auto *picFrame = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
        if (picFrame && picFrame->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover) {
            if (mimeType) *mimeType = QString::fromUtf8(picFrame->mimeType().toCString(true));
            // Copy data instead of using fromRawData (which doesn't own the data)
            return QByteArray(reinterpret_cast<const char*>(picFrame->picture().data()), picFrame->picture().size());
        }
    }

    // Fallback: any picture frame
    for (const auto *frame : frames) {
        auto *picFrame = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
        if (picFrame) {
            if (mimeType) *mimeType = QString::fromUtf8(picFrame->mimeType().toCString(true));
            return QByteArray(reinterpret_cast<const char*>(picFrame->picture().data()), picFrame->picture().size());
        }
    }

    return std::nullopt;
}

std::optional<QByteArray> TrackMetadata::extractCoverArtFlac(TagLib::FLAC::File *file, QString *mimeType) const
{
    if (!file) return std::nullopt;

    auto picList = file->pictureList();
    for (const auto *pic : picList) {
        if (pic->type() == TagLib::FLAC::Picture::FrontCover) {
            if (mimeType) *mimeType = QString::fromUtf8(pic->mimeType().toCString(true));
            // Copy data instead of using fromRawData (which doesn't own the data)
            return QByteArray(reinterpret_cast<const char*>(pic->data().data()), pic->data().size());
        }
    }

    // Fallback: any picture
    if (!picList.isEmpty()) {
        auto *pic = picList[0];
        if (mimeType) *mimeType = QString::fromUtf8(pic->mimeType().toCString(true));
        return QByteArray(reinterpret_cast<const char*>(pic->data().data()), pic->data().size());
    }

    return std::nullopt;
}

std::optional<QByteArray> TrackMetadata::extractCoverArtMp4(TagLib::MP4::File *file, QString *mimeType) const
{
    if (!file) return std::nullopt;

    auto *tag = file->tag();
    if (!tag) return std::nullopt;

    // MP4 cover art is in "covr" atom - access via itemMap
    auto itemMap = tag->itemMap();
    auto it = itemMap.find("covr");
    if (it != itemMap.end()) {
        const TagLib::MP4::Item &item = it->second;
        // Try to get cover art from the item
        TagLib::MP4::CoverArtList coverArt = item.toCoverArtList();
        for (const auto &art : coverArt) {
            if (mimeType) {
                if (art.format() == TagLib::MP4::CoverArt::JPEG) *mimeType = "image/jpeg";
                else if (art.format() == TagLib::MP4::CoverArt::PNG) *mimeType = "image/png";
                else *mimeType = "image/jpeg";
            }
            // Copy data instead of using fromRawData (which doesn't own the data)
            return QByteArray(reinterpret_cast<const char*>(art.data().data()), art.data().size());
        }
    }

    return std::nullopt;
}

std::optional<QByteArray> TrackMetadata::extractCoverArtVorbis(TagLib::Vorbis::File *file, QString *mimeType) const
{
    if (!file) return std::nullopt;

    auto *tag = file->tag();
    if (!tag) return std::nullopt;

    // Vorbis comments can have METADATA_BLOCK_PICTURE (base64 encoded)
    TagLib::Ogg::XiphComment *xiphComment = dynamic_cast<TagLib::Ogg::XiphComment*>(tag);
    if (!xiphComment) return std::nullopt;

    // fieldListMap returns std::map<TagLib::String, TagLib::StringList>
    auto fieldMap = xiphComment->fieldListMap();
    TagLib::String key = "METADATA_BLOCK_PICTURE";
    auto it = fieldMap.find(key);
    if (it == fieldMap.end()) {
        return std::nullopt;
    }

    const TagLib::StringList &pictureFields = it->second;
    for (const auto &picData : pictureFields) {
        QByteArray decoded = QByteArray::fromBase64(picData.toCString(true));
        if (!decoded.isEmpty()) {
            if (mimeType) *mimeType = "image/jpeg"; // Assume JPEG, actual type in decoded data
            return decoded;
        }
    }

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

// Placeholder implementations for format-specific extraction (not used in simplified version)
void TrackMetadata::extractId3v2(TagLib::ID3v2::Tag *, Metadata &) const {}
void TrackMetadata::extractXiphComment(TagLib::Ogg::XiphComment *, Metadata &) const {}
void TrackMetadata::extractFlac(TagLib::FLAC::File *, Metadata &) const {}
void TrackMetadata::extractMp4(TagLib::MP4::File *, Metadata &) const {}
void TrackMetadata::extractApe(TagLib::APE::File *, Metadata &) const {}
void TrackMetadata::extractVorbis(TagLib::Vorbis::File *, Metadata &) const {}

QString TrackMetadata::getFrameText(TagLib::ID3v2::Tag *, const char *) { return QString(); }
QString TrackMetadata::getXiphField(TagLib::Ogg::XiphComment *, const char *) { return QString(); }
int TrackMetadata::getXiphInt(TagLib::Ogg::XiphComment *, const char *) { return 0; }
double TrackMetadata::parseReplayGain(const QString &value)
{
    QString cleaned = value.trimmed();
    cleaned.remove(QRegularExpression("[^0-9.\\-+]"));
    return cleaned.toDouble();
}