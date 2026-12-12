#include "audiovisualizer_fft.h"

#include <algorithm>
#include <cmath>

namespace QuesterViz {

QVector<double> magnitudesFromAndroidFft(const QByteArray &fft)
{
    const int n = fft.size();
    if (n < 4)
        return {};

    const auto *raw = reinterpret_cast<const signed char *>(fft.constData());
    const int half = n / 2;
    QVector<double> magnitudes(half + 1);
    magnitudes[0] = std::abs(static_cast<double>(raw[0]));
    magnitudes[half] = std::abs(static_cast<double>(raw[1]));
    for (int k = 1; k < half; ++k) {
        const double re = raw[2 * k];
        const double im = raw[2 * k + 1];
        magnitudes[k] = std::hypot(re, im);
    }
    return magnitudes;
}

QVector<BarRange> logBarRanges(int numBars, int fftSize, int sampleRate,
                               double minHz, double maxHz)
{
    QVector<BarRange> ranges;
    if (numBars <= 0 || fftSize < 4 || sampleRate <= 0)
        return ranges;

    const int numBins = fftSize / 2 + 1;
    const int firstBin = 1;      // skip DC
    const int lastBin = numBins - 1;
    maxHz = std::min(maxHz, sampleRate / 2.0);
    if (maxHz <= 0.0)
        return ranges;
    minHz = std::clamp(minHz, 1.0, maxHz / 2.0);

    const double binsPerHz = static_cast<double>(fftSize) / sampleRate;
    ranges.reserve(numBars);
    for (int i = 0; i < numBars; ++i) {
        const double startHz = minHz * std::pow(maxHz / minHz, double(i) / numBars);
        const double endHz = minHz * std::pow(maxHz / minHz, double(i + 1) / numBars);
        int start = static_cast<int>(std::floor(startHz * binsPerHz));
        int end = static_cast<int>(std::ceil(endHz * binsPerHz));
        start = std::clamp(start, firstBin, lastBin);
        end = std::clamp(end, firstBin, lastBin + 1);
        if (end <= start)
            end = std::min(start + 1, lastBin + 1);
        ranges.push_back({start, end});
    }
    return ranges;
}

QVector<double> barValuesFromFft(const QByteArray &fft, int sampleRate, int numBars,
                                 double minHz, double maxHz)
{
    QVector<double> bars(std::max(0, numBars), 0.0);
    const QVector<double> magnitudes = magnitudesFromAndroidFft(fft);
    if (magnitudes.isEmpty() || numBars <= 0)
        return bars;

    const int leftBars = numBars / 2;
    const int rightBars = numBars - leftBars;

    const auto fill = [&](int barCount, int offset, bool reverse) {
        const QVector<BarRange> ranges =
            logBarRanges(barCount, fft.size(), sampleRate, minHz, maxHz);
        for (int i = 0; i < ranges.size(); ++i) {
            double maxMagnitude = 0.0;
            for (int bin = ranges[i].start;
                 bin < ranges[i].end && bin < magnitudes.size(); ++bin) {
                maxMagnitude = std::max(maxMagnitude, magnitudes[bin]);
            }
            const int target = reverse ? offset + barCount - 1 - i : offset + i;
            bars[target] = maxMagnitude;
        }
    };

    fill(leftBars, 0, true);
    fill(rightBars, leftBars, false);
    return bars;
}

} // namespace QuesterViz
