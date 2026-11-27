// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "visualizer.h"

#include <cmath>

namespace {

constexpr qreal Pi = 3.14159265358979323846;
constexpr qreal MinFrequency = 40.0;   // Hz
constexpr qreal MaxFrequency = 16000.0; // Hz
constexpr qreal PeakDecayPerTick = 0.995;
constexpr qreal AttackBlend = 0.55;    // fast rise
constexpr qreal ReleaseBlend = 0.86;   // slower fall

QVector<qreal> hannWindow(qsizetype size)
{
    QVector<qreal> window(size);
    for (qsizetype i = 0; i < size; ++i) {
        window[i] = 0.5 * (1.0 - std::cos(2.0 * Pi * qreal(i) / qreal(size - 1)));
    }
    return window;
}

//! In-place iterative radix-2 FFT over split real/imaginary arrays.
void fft(QVector<double> &re, QVector<double> &im)
{
    const qsizetype n = re.size();
    for (qsizetype i = 1, j = 0; i < n; ++i) {
        qsizetype bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (qsizetype len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * Pi / double(len);
        const double wLenRe = std::cos(angle);
        const double wLenIm = std::sin(angle);
        for (qsizetype i = 0; i < n; i += len) {
            double wRe = 1.0;
            double wIm = 0.0;
            for (qsizetype j = 0; j < len / 2; ++j) {
                const double uRe = re[i + j];
                const double uIm = im[i + j];
                const double vRe = re[i + j + len / 2] * wRe - im[i + j + len / 2] * wIm;
                const double vIm = re[i + j + len / 2] * wIm + im[i + j + len / 2] * wRe;
                re[i + j] = uRe + vRe;
                im[i + j] = uIm + vIm;
                re[i + j + len / 2] = uRe - vRe;
                im[i + j + len / 2] = uIm - vIm;
                const double wReNext = wRe * wLenRe - wIm * wLenIm;
                wIm = wRe * wLenIm + wIm * wLenRe;
                wRe = wReNext;
            }
        }
    }
}

} // namespace

Visualizer::Visualizer(QObject *parent)
    : QObject(parent)
{
    m_ring.fill(0.0f, RingCapacity);
    m_bands.fill(0.0, m_bandCount);
    m_timer.setInterval(16); // ~60 FPS
    connect(&m_timer, &QTimer::timeout, this, &Visualizer::tick);
}

int Visualizer::bandCount() const
{
    return m_bandCount;
}

void Visualizer::setBandCount(int bandCount)
{
    bandCount = qBound(8, bandCount, 128);
    if (m_bandCount == bandCount) {
        return;
    }
    m_bandCount = bandCount;
    m_bands.fill(0.0, m_bandCount);
    m_peak = 0.0;
    Q_EMIT bandCountChanged();
    Q_EMIT bandsChanged();
}

const QVector<qreal> &Visualizer::bands() const
{
    return m_bands;
}

bool Visualizer::active() const
{
    return m_active;
}

void Visualizer::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    if (m_active) {
        ensureTimerRunning();
    }
    Q_EMIT activeChanged();
}

void Visualizer::addBuffer(const QAudioBuffer &buffer)
{
    const QAudioFormat format = buffer.format();
    if (!format.isValid() || format.sampleRate() <= 0 || format.channelCount() <= 0) {
        return;
    }
    if (format.sampleRate() != m_sampleRate) {
        m_sampleRate = format.sampleRate();
        m_peak = 0.0;
    }

    const int channels = format.channelCount();
    const qsizetype frames = buffer.frameCount();

    switch (format.sampleFormat()) {
    case QAudioFormat::Int16: {
        const qint16 *samples = buffer.data<qint16>();
        for (qsizetype f = 0; f < frames; ++f) {
            float sum = 0.0f;
            for (int c = 0; c < channels; ++c) {
                sum += float(samples[f * channels + c]);
            }
            m_ring[m_writePos] = sum / float(channels) / 32768.0f;
            m_writePos = (m_writePos + 1) % RingCapacity;
        }
        m_available = qMin(RingCapacity, m_available + frames);
        break;
    }
    case QAudioFormat::Float: {
        const float *samples = buffer.data<float>();
        for (qsizetype f = 0; f < frames; ++f) {
            float sum = 0.0f;
            for (int c = 0; c < channels; ++c) {
                sum += samples[f * channels + c];
            }
            m_ring[m_writePos] = sum / float(channels);
            m_writePos = (m_writePos + 1) % RingCapacity;
        }
        m_available = qMin(RingCapacity, m_available + frames);
        break;
    }
    default:
        return; // unsupported sample format; keep the previous analysis
    }

    m_idleTicks = 0;
    if (m_active) {
        ensureTimerRunning();
    }
}

void Visualizer::tick()
{
    computeBands();
    Q_EMIT bandsChanged();

    // Stop the timer when nothing plays and the bars have decayed away.
    if (!m_active && ++m_idleTicks > 40) {
        bool allFlat = true;
        for (const qreal band : std::as_const(m_bands)) {
            if (band > 0.01) {
                allFlat = false;
                break;
            }
        }
        if (allFlat) {
            m_timer.stop();
        }
    }
}

void Visualizer::ensureTimerRunning()
{
    if (!m_timer.isActive()) {
        m_idleTicks = 0;
        m_timer.start();
    }
}

void Visualizer::computeBands()
{
    if (m_available < 64) {
        // Hardly any data yet: just let the bars decay.
        for (qreal &band : m_bands) {
            band *= ReleaseBlend;
        }
        return;
    }

    static const QVector<qreal> window = hannWindow(WindowSize);
    const qsizetype usable = qMin(m_available, WindowSize);

    QVector<double> re(WindowSize, 0.0);
    QVector<double> im(WindowSize, 0.0);
    for (qsizetype i = 0; i < usable; ++i) {
        const qsizetype index = (m_writePos - usable + i + RingCapacity * 2) % RingCapacity;
        re[i] = double(m_ring.at(index)) * window.at(i);
    }

    fft(re, im);

    const qsizetype bins = WindowSize / 2;
    const double binHz = double(m_sampleRate) / double(WindowSize);
    const double minF = MinFrequency;
    const double maxF = qMin<double>(MaxFrequency, double(m_sampleRate) / 2.0);

    QVector<qreal> raw(m_bandCount, 0.0);
    qreal frameMax = 0.0;
    for (int band = 0; band < m_bandCount; ++band) {
        const double fLo = minF * std::pow(maxF / minF, double(band) / double(m_bandCount));
        const double fHi = minF * std::pow(maxF / minF, double(band + 1) / double(m_bandCount));
        qsizetype binLo = qBound<qsizetype>(1, qsizetype(fLo / binHz), bins - 1);
        qsizetype binHi = qBound<qsizetype>(binLo + 1, qsizetype(fHi / binHz), bins);
        double sum = 0.0;
        for (qsizetype bin = binLo; bin < binHi; ++bin) {
            sum += std::sqrt(re[bin] * re[bin] + im[bin] * im[bin]);
        }
        const qreal value = sum / qreal(binHi - binLo);
        raw[band] = value;
        frameMax = qMax(frameMax, value);
    }

    // Adaptive normalization: peaks decay slowly so quiet passages still show.
    m_peak = qMax<qreal>(m_peak * PeakDecayPerTick, frameMax);
    const qreal scale = m_peak > 1e-6 ? 1.0 / m_peak : 0.0;

    for (int band = 0; band < m_bandCount; ++band) {
        const qreal target = qBound<qreal>(0.0, raw[band] * scale, 1.0);
        const qreal current = m_bands.at(band);
        m_bands[band] = target > current
            ? current + (target - current) * AttackBlend
            : current * ReleaseBlend;
    }
}

#include "moc_visualizer.cpp"
