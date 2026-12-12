#include <QtTest>

#include "audiovisualizer_fft.h"

class TestVisualizerFft : public QObject
{
    Q_OBJECT

private slots:
    void decodesAndroidFftLayout();
    void mapsLogRangesWithinBins();
    void centersBass();
};

void TestVisualizerFft::decodesAndroidFftLayout()
{
    QByteArray fft(8, '\0');
    const signed char values[] = {10, -20, 3, 4, -6, 8, 0, 0};
    for (int i = 0; i < 8; ++i)
        fft[i] = static_cast<char>(values[i]);

    const QVector<double> mags = QuesterViz::magnitudesFromAndroidFft(fft);
    QCOMPARE(mags.size(), 5);
    QCOMPARE(mags[0], 10.0); // DC
    QCOMPARE(mags[4], 20.0); // Nyquist
    QCOMPARE(mags[1], 5.0);  // (3, 4)
    QCOMPARE(mags[2], 10.0); // (-6, 8)
    QCOMPARE(mags[3], 0.0);
}

void TestVisualizerFft::mapsLogRangesWithinBins()
{
    const auto ranges = QuesterViz::logBarRanges(32, 1024, 44100);
    QCOMPARE(ranges.size(), 32);
    for (int i = 0; i < ranges.size(); ++i) {
        QVERIFY(ranges[i].start >= 1);       // never DC
        QVERIFY(ranges[i].end <= 513);       // captureSize/2 + 1 bins
        QVERIFY(ranges[i].start < ranges[i].end);
        if (i > 0)
            QVERIFY(ranges[i].start >= ranges[i - 1].start);
    }
    // 12 kHz at 1024 samples / 44.1 kHz is around bin 279.
    QVERIFY(ranges.last().end > 200);
}

void TestVisualizerFft::centersBass()
{
    QByteArray fft(1024, '\0');
    // Bin 100 (~4.3 kHz at 44.1 kHz) lands in the highest range with 4 bars.
    fft[200] = 100;

    const QVector<double> bars = QuesterViz::barValuesFromFft(fft, 44100, 4);
    QCOMPARE(bars.size(), 4);
    QCOMPARE(bars[0], 100.0);
    QCOMPARE(bars[1], 0.0);
    QCOMPARE(bars[2], 0.0);
    QCOMPARE(bars[3], 100.0);
}

QTEST_MAIN(TestVisualizerFft)
#include "test_visualizerfft.moc"
