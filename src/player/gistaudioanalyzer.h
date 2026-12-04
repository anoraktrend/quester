#ifndef GISTAUDIOANALYZER_H
#define GISTAUDIOANALYZER_H

#include <QObject>
#include <QQueue>
#include <QSet>
#include <QUrl>
#include <QVector>
#include <memory>
#include <vector>
#ifdef QUESTER_USE_GSTREAMER_ANALYZER
#include <QTimer>
#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#else
#include <QAudioDecoder>
class QAudioBuffer;
#endif

template <typename T>
class Gist;

class GistAudioAnalyzer : public QObject
{
    Q_OBJECT

public:
    static constexpr int FeatureCount = 14;

    explicit GistAudioAnalyzer(QObject *parent = nullptr);
    ~GistAudioAnalyzer() override;

    bool enqueue(const QUrl &url);
    bool isBusy() const;

Q_SIGNALS:
    void featuresReady(const QUrl &url, const QVector<double> &features, qint64 sourceMtime);
    void trackFinished(const QUrl &url, bool success);
    void queueFinished();

private:
    void startNext();
#ifndef QUESTER_USE_GSTREAMER_ANALYZER
    void processAvailableBuffers();
    void processBuffer(const QAudioBuffer &buffer);
#else
    void pollGstreamer();
    void processGstreamerSample(GstSample *sample);
    void clearGstreamerPipeline();
#endif
    void accumulateFrame();
    void finishCurrent(bool stopDecoder = false);

#ifndef QUESTER_USE_GSTREAMER_ANALYZER
    QAudioDecoder *m_decoder = nullptr;
#else
    QTimer m_pollTimer;
    GstElement *m_pipeline = nullptr;
    GstElement *m_appSink = nullptr;
    GstBus *m_bus = nullptr;
#endif
    QQueue<QUrl> m_pending;
    QSet<QString> m_seenSources;
    QUrl m_currentUrl;
    qint64 m_sourceMtime = 0;
    qint64 m_samplesProcessed = 0;
    qint64 m_sampleLimit = 0;
    int m_sampleRate = 0;
    int m_frameFill = 0;
    int m_frameCount = 0;
    int m_featureCount = 0;
    bool m_queueActive = false;
    std::vector<double> m_frame;
    std::unique_ptr<Gist<double>> m_gist;
    QVector<double> m_featureSums;
};

#endif // GISTAUDIOANALYZER_H
