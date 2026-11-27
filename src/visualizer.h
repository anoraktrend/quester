// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QObject>
#include <QAudioBuffer>
#include <QAudioFormat>
#include <QQmlEngine>
#include <QTimer>
#include <QVector>

//! Real-time spectrum analyzer fed with QAudioBuffers from the playback engine.
//!
//! Mixes incoming buffers down to mono, keeps a ring of recent samples, and
//! on a 60 FPS timer computes a Hann-windowed FFT whose magnitudes are
//! mapped to log-spaced bands, peak-normalized and smoothed. The smoothed
//! magnitudes are exposed to QML as the `bands` property (values in [0, 1])
//! for rendering with a Canvas.
class Visualizer : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    //! Number of spectrum bars.
    Q_PROPERTY(int bandCount READ bandCount WRITE setBandCount NOTIFY bandCountChanged)
    //! Smoothed magnitudes in [0, 1], one entry per band.
    Q_PROPERTY(QVector<qreal> bands READ bands NOTIFY bandsChanged)
    //! Enables the 60 FPS update timer (set by the page that renders bands).
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    explicit Visualizer(QObject *parent = nullptr);

    int bandCount() const;
    void setBandCount(int bandCount);
    const QVector<qreal> &bands() const;
    bool active() const;
    void setActive(bool active);

    //! Feeds one decoded audio buffer (any channel layout; mixed to mono).
    void addBuffer(const QAudioBuffer &buffer);

Q_SIGNALS:
    void bandCountChanged();
    void bandsChanged();
    void activeChanged();

private:
    void tick();
    void computeBands();
    void ensureTimerRunning();

    QTimer m_timer;
    QVector<float> m_ring; //!< mono mixdown ring buffer
    qsizetype m_writePos = 0;
    qsizetype m_available = 0;
    int m_sampleRate = 44100;

    QVector<qreal> m_bands;
    int m_bandCount = 48;
    qreal m_peak = 0.0;
    int m_idleTicks = 0;
    bool m_active = false;

    static constexpr qsizetype RingCapacity = 8192;
    static constexpr qsizetype WindowSize = 2048;
};
