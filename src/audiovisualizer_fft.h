#pragma once

#include <QByteArray>
#include <QVector>

// Pure decode/mapping for android.media.audiofx.Visualizer FFT frames.
// Kept free of Qt Multimedia and JNI so it can be unit-tested on desktop.
namespace QuesterViz {

struct BarRange
{
    int start; // inclusive bin index
    int end;   // exclusive bin index
};

// Android Visualizer FFT layout (capture size n):
//   [0]      real part of DC
//   [1]      real part of Nyquist
//   [2k]     real part of bin k, k = 1 .. n/2 - 1
//   [2k + 1] imaginary part of bin k
// Values are signed 8-bit. Returns n/2 + 1 linear magnitudes.
QVector<double> magnitudesFromAndroidFft(const QByteArray &fft);

// Logarithmically spaced bin ranges over [minHz, maxHz].
// maxHz is capped at sampleRate / 2; ranges never include DC and are clamped
// to the available bins, so every range has at least one bin.
QVector<BarRange> logBarRanges(int numBars, int fftSize, int sampleRate,
                               double minHz = 40.0, double maxHz = 12000.0);

// Maps one FFT frame to numBars values with low frequencies at the centre and
// high frequencies at both edges, matching the desktop bar layout.
QVector<double> barValuesFromFft(const QByteArray &fft, int sampleRate, int numBars,
                                 double minHz = 40.0, double maxHz = 12000.0);

} // namespace QuesterViz
