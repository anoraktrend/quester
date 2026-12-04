#include "gistaudioanalyzer.h"
#include <QAudioFormat>
#include <QFileInfo>
#include <QDebug>
#include "Gist.h"
#include <algorithm>
#include <cmath>
#ifndef QUESTER_USE_GSTREAMER_ANALYZER
#include <QAudioBuffer>
#include <QAudioDecoder>
#else
#include <QtEndian>
#endif

namespace {
constexpr int FrameSize = 2048;
constexpr int AnalysisSeconds = 4;
constexpr int FramesPerFeatureSample = 4;
constexpr int MfccCount = GistAudioAnalyzer::FeatureCount - 6;

#ifdef QUESTER_USE_GSTREAMER_ANALYZER
constexpr int AnalysisSampleRate = 44100;
#endif
}

GistAudioAnalyzer::GistAudioAnalyzer(QObject *parent)
    : QObject(parent)
#ifndef QUESTER_USE_GSTREAMER_ANALYZER
    , m_decoder(new QAudioDecoder(this))
#endif
    , m_frame(FrameSize, 0.0)
    , m_featureSums(FeatureCount, 0.0)
{
#ifdef QUESTER_USE_GSTREAMER_ANALYZER
    gst_init(nullptr, nullptr);
    m_pollTimer.setInterval(5);
    connect(&m_pollTimer, &QTimer::timeout, this, &GistAudioAnalyzer::pollGstreamer);
#else
    QAudioFormat outputFormat;
    outputFormat.setSampleRate(44100);
    outputFormat.setChannelCount(1);
    outputFormat.setSampleFormat(QAudioFormat::Int16);
    m_decoder->setAudioFormat(outputFormat);

    connect(m_decoder, &QAudioDecoder::bufferReady, this, &GistAudioAnalyzer::processAvailableBuffers);
    connect(m_decoder, &QAudioDecoder::finished, this, [this]() {
        finishCurrent();
    });
    connect(m_decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this, [this](QAudioDecoder::Error) {
        if (m_currentUrl.isValid()) {
            qWarning() << "GIST analysis failed for" << m_currentUrl << m_decoder->errorString();
            const QString key = m_currentUrl.toString(QUrl::FullyEncoded)
                                + QLatin1Char('|') + QString::number(m_sourceMtime);
            m_seenSources.remove(key);
            finishCurrent(true);
        }
    });
#endif
}

GistAudioAnalyzer::~GistAudioAnalyzer()
{
#ifdef QUESTER_USE_GSTREAMER_ANALYZER
    clearGstreamerPipeline();
#endif
}

bool GistAudioAnalyzer::enqueue(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;

    const QFileInfo file(url.toLocalFile());
    if (!file.isFile())
        return false;

    const qint64 mtime = file.lastModified().toMSecsSinceEpoch();
    const QString key = url.toString(QUrl::FullyEncoded) + QLatin1Char('|') + QString::number(mtime);
    if (m_seenSources.contains(key))
        return false;

    m_seenSources.insert(key);
    m_pending.enqueue(url);
    m_queueActive = true;
    if (!m_currentUrl.isValid())
        startNext();
    return true;
}

bool GistAudioAnalyzer::isBusy() const
{
    return m_queueActive;
}

void GistAudioAnalyzer::startNext()
{
    while (!m_pending.isEmpty()) {
        const QUrl url = m_pending.dequeue();
        const QFileInfo file(url.toLocalFile());
        if (!file.isFile()) {
            Q_EMIT trackFinished(url, false);
            continue;
        }

        m_currentUrl = url;
        m_sourceMtime = file.lastModified().toMSecsSinceEpoch();
        m_samplesProcessed = 0;
        m_sampleRate = 0;
#ifdef QUESTER_USE_GSTREAMER_ANALYZER
        m_sampleRate = AnalysisSampleRate;
        m_sampleLimit = static_cast<qint64>(m_sampleRate) * AnalysisSeconds;
        m_gist = std::make_unique<Gist<double>>(FrameSize, m_sampleRate);
#else
        m_sampleLimit = 0;
#endif
        m_frameFill = 0;
        m_frameCount = 0;
        m_featureCount = 0;
        std::fill(m_frame.begin(), m_frame.end(), 0.0);
        std::fill(m_featureSums.begin(), m_featureSums.end(), 0.0);
#ifndef QUESTER_USE_GSTREAMER_ANALYZER
        m_gist.reset();

        m_decoder->setSource(url);
        m_decoder->start();
#else
        const QString description = QStringLiteral(
            "uridecodebin uri=\"%1\" caps=\"audio/x-raw\" ! audioconvert ! audioresample ! "
            "audio/x-raw,format=S16LE,channels=1,rate=44100,layout=interleaved ! "
            "appsink name=analysis_sink sync=false max-buffers=4 drop=false wait-on-eos=false")
                                       .arg(url.toString(QUrl::FullyEncoded));
        const QByteArray pipelineDescription = description.toUtf8();
        GError *error = nullptr;
        m_pipeline = gst_parse_launch(pipelineDescription.constData(), &error);
        if (!m_pipeline || error) {
            qWarning() << "Failed to create GIST decoder for" << url
                       << (error ? error->message : "GStreamer returned no pipeline");
            if (error)
                g_error_free(error);
            const QString key = url.toString(QUrl::FullyEncoded)
                                + QLatin1Char('|') + QString::number(m_sourceMtime);
            m_seenSources.remove(key);
            finishCurrent(true);
            return;
        }

        m_appSink = gst_bin_get_by_name(GST_BIN(m_pipeline), "analysis_sink");
        m_bus = gst_element_get_bus(m_pipeline);
        if (!m_appSink || !m_bus || gst_element_set_state(m_pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            qWarning() << "Failed to start GIST decoder for" << url;
            const QString key = url.toString(QUrl::FullyEncoded)
                                + QLatin1Char('|') + QString::number(m_sourceMtime);
            m_seenSources.remove(key);
            finishCurrent(true);
            return;
        }
        m_pollTimer.start();
#endif
        return;
    }

    if (m_queueActive) {
        m_queueActive = false;
        Q_EMIT queueFinished();
    }
}

#ifndef QUESTER_USE_GSTREAMER_ANALYZER
void GistAudioAnalyzer::processAvailableBuffers()
{
    const QUrl decodingUrl = m_currentUrl;
    while (m_currentUrl == decodingUrl && m_decoder->bufferAvailable()) {
        const QAudioBuffer buffer = m_decoder->read();
        if (buffer.isValid())
            processBuffer(buffer);
    }
}

void GistAudioAnalyzer::processBuffer(const QAudioBuffer &buffer)
{
    const QAudioFormat format = buffer.format();
    const int channels = format.channelCount();
    const int bytesPerSample = format.bytesPerSample();
    if (channels <= 0 || bytesPerSample <= 0 || format.sampleRate() <= 0)
        return;

    if (m_sampleRate != format.sampleRate()) {
        m_sampleRate = format.sampleRate();
        m_sampleLimit = static_cast<qint64>(m_sampleRate) * AnalysisSeconds;
        m_gist = std::make_unique<Gist<double>>(FrameSize, m_sampleRate);
        m_frameFill = 0;
    }

    const auto *samples = buffer.constData<uchar>();
    for (qsizetype frame = 0; frame < buffer.frameCount(); ++frame) {
        if (m_samplesProcessed >= m_sampleLimit) {
            finishCurrent(true);
            return;
        }

        double mono = 0.0;
        for (int channel = 0; channel < channels; ++channel) {
            const qsizetype sampleIndex = frame * channels + channel;
            mono += format.normalizedSampleValue(samples + sampleIndex * bytesPerSample);
        }
        m_frame[m_frameFill++] = mono / channels;
        ++m_samplesProcessed;

        if (m_frameFill == FrameSize) {
            m_frameFill = 0;
            if ((m_frameCount++ % FramesPerFeatureSample) == 0)
                accumulateFrame();
        }
    }

    if (m_samplesProcessed >= m_sampleLimit)
        finishCurrent(true);
}
#else
void GistAudioAnalyzer::pollGstreamer()
{
    while (m_currentUrl.isValid()) {
        GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(m_appSink), 0);
        if (!sample)
            break;
        processGstreamerSample(sample);
        gst_sample_unref(sample);
    }

    if (!m_currentUrl.isValid())
        return;

    GstMessage *message = gst_bus_pop_filtered(m_bus, static_cast<GstMessageType>(
        GST_MESSAGE_ERROR | GST_MESSAGE_EOS));
    if (!message)
        return;

    if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        GError *error = nullptr;
        gchar *debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        qWarning() << "GIST analysis failed for" << m_currentUrl
                   << (error ? error->message : "GStreamer decoding error")
                   << (debug ? debug : "");
        if (error)
            g_error_free(error);
        g_free(debug);
        const QString key = m_currentUrl.toString(QUrl::FullyEncoded)
                            + QLatin1Char('|') + QString::number(m_sourceMtime);
        m_seenSources.remove(key);
        gst_message_unref(message);
        finishCurrent(true);
        return;
    }

    gst_message_unref(message);
    finishCurrent(false);
}

void GistAudioAnalyzer::processGstreamerSample(GstSample *sample)
{
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    if (!buffer)
        return;

    GstMapInfo map;
    if (!gst_buffer_map(buffer, &map, GST_MAP_READ))
        return;

    const qsizetype sampleCount = static_cast<qsizetype>(map.size / sizeof(qint16));
    for (qsizetype i = 0; i < sampleCount; ++i) {
        const qint16 pcm = qFromLittleEndian<qint16>(map.data + i * sizeof(qint16));
        m_frame[m_frameFill++] = static_cast<double>(pcm) / 32768.0;
        ++m_samplesProcessed;

        if (m_frameFill == FrameSize) {
            m_frameFill = 0;
            if ((m_frameCount++ % FramesPerFeatureSample) == 0)
                accumulateFrame();
        }

        if (m_samplesProcessed >= m_sampleLimit) {
            gst_buffer_unmap(buffer, &map);
            finishCurrent(true);
            return;
        }
    }

    gst_buffer_unmap(buffer, &map);
}

void GistAudioAnalyzer::clearGstreamerPipeline()
{
    m_pollTimer.stop();
    if (m_pipeline)
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
    if (m_appSink)
        gst_object_unref(m_appSink);
    if (m_bus)
        gst_object_unref(m_bus);
    if (m_pipeline)
        gst_object_unref(m_pipeline);
    m_appSink = nullptr;
    m_bus = nullptr;
    m_pipeline = nullptr;
}
#endif

void GistAudioAnalyzer::accumulateFrame()
{
    if (!m_gist)
        return;

    m_gist->processAudioFrame(m_frame);
    const auto &spectrum = m_gist->getMagnitudeSpectrum();
    const double spectrumSize = static_cast<double>(std::max<size_t>(1, spectrum.size()));

    m_featureSums[0] += m_gist->rootMeanSquare();
    m_featureSums[1] += m_gist->spectralCentroid() / spectrumSize;
    m_featureSums[2] += m_gist->spectralRolloff();
    m_featureSums[3] += m_gist->spectralFlatness();
    m_featureSums[4] += m_gist->zeroCrossingRate();
    m_featureSums[5] += m_gist->spectralCrest();

    const auto &mfcc = m_gist->getMelFrequencyCepstralCoefficients();
    for (int i = 0; i < MfccCount; ++i) {
        if (i < static_cast<int>(mfcc.size()))
            m_featureSums[6 + i] += mfcc.at(i);
    }
    ++m_featureCount;
}

void GistAudioAnalyzer::finishCurrent(bool stopDecoder)
{
    if (!m_currentUrl.isValid())
        return;

    const QUrl completedUrl = m_currentUrl;
    const qint64 completedMtime = m_sourceMtime;
    m_currentUrl.clear();
#ifndef QUESTER_USE_GSTREAMER_ANALYZER
    if (stopDecoder)
        m_decoder->stop();
#else
    Q_UNUSED(stopDecoder);
    clearGstreamerPipeline();
#endif

    if (m_featureCount > 0) {
        QVector<double> features(FeatureCount);
        for (int i = 0; i < FeatureCount; ++i) {
            const double value = m_featureSums.at(i) / m_featureCount;
            features[i] = std::isfinite(value) ? value : 0.0;
        }
        Q_EMIT featuresReady(completedUrl, features, completedMtime);
    }
    Q_EMIT trackFinished(completedUrl, m_featureCount > 0);

    m_gist.reset();
    startNext();
}
