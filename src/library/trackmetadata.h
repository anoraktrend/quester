#ifndef TRACKMETADATA_H
#define TRACKMETADATA_H

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QByteArray>
#include <optional>
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/id3v2tag.h>
#include <taglib/id3v2frame.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/xiphcomment.h>
#include <taglib/flacfile.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/apefile.h>
#include <taglib/apetag.h>
#include <taglib/apeitem.h>
#include <taglib/vorbisfile.h>

class TrackMetadata : public QObject
{
    Q_OBJECT
public:
    explicit TrackMetadata(QObject *parent = nullptr);
    ~TrackMetadata() override = default;

    struct Metadata {
        QString title;
        QString artist;
        QString album;
        QString albumArtist;
        QString composer;
        QString genre;
        QString comment;
        int year = 0;
        int trackNumber = 0;
        int discNumber = 0;
        int bpm = 0;
        qint64 duration = 0; // milliseconds
        QString lyrics;
        double replayGainTrackGain = 0.0;
        double replayGainTrackPeak = 0.0;
        double replayGainAlbumGain = 0.0;
        double replayGainAlbumPeak = 0.0;
        QString musicBrainzTrackId;
        QString musicBrainzArtistId;
        QString musicBrainzAlbumId;
        QString musicBrainzAlbumArtistId;
        QString musicBrainzReleaseGroupId;
        QString musicBrainzWorkId;
        QString acoustIdFingerprint;
        QString acoustIdId;
        QByteArray coverArtData;
        QString coverArtMime;
        bool hasEmbeddedArt = false;
    };

    // Extract metadata from file using TagLib (primary)
    std::optional<Metadata> extract(const QString &filePath) const;

    // Extract cover art specifically
    std::optional<QByteArray> extractCoverArt(const QString &filePath, QString *mimeType = nullptr) const;

    // Compute file hash for change detection
    static QByteArray computeFileHash(const QString &filePath);

    // Supported MIME types
    static QStringList supportedMimeTypes();
    static bool isSupported(const QString &filePath);

private:
    // TagLib extraction
    std::optional<Metadata> extractWithTagLib(const QString &filePath) const;
    void extractId3v2(TagLib::ID3v2::Tag *tag, Metadata &meta) const;
    void extractXiphComment(TagLib::Ogg::XiphComment *tag, Metadata &meta) const;
    void extractFlac(TagLib::FLAC::File *file, Metadata &meta) const;
    void extractMp4(TagLib::MP4::File *file, Metadata &meta) const;
    void extractApe(TagLib::APE::File *file, Metadata &meta) const;
    void extractVorbis(TagLib::Vorbis::File *file, Metadata &meta) const;

    // Cover art extraction
    std::optional<QByteArray> extractCoverArtId3v2(TagLib::ID3v2::Tag *tag, QString *mimeType) const;
    std::optional<QByteArray> extractCoverArtFlac(TagLib::FLAC::File *file, QString *mimeType) const;
    std::optional<QByteArray> extractCoverArtMp4(TagLib::MP4::File *file, QString *mimeType) const;
    std::optional<QByteArray> extractCoverArtVorbis(TagLib::Vorbis::File *file, QString *mimeType) const;

    // Helper to get frame text
    static QString getFrameText(TagLib::ID3v2::Tag *tag, const char *frameId);
    static QString getTagField(const TagLib::Tag *tag, const char *field);
    static int getTagInt(const TagLib::Tag *tag, const char *field);
    static QString getXiphField(TagLib::Ogg::XiphComment *tag, const char *field);
    static int getXiphInt(TagLib::Ogg::XiphComment *tag, const char *field);

    // ReplayGain parsing
    static double parseReplayGain(const QString &value);
};

#endif // TRACKMETADATA_H