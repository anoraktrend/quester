#include <QtTest>

#include <cmath>

#include "theming/materialpalette.h"

class TestMaterialPalette : public QObject
{
    Q_OBJECT

private slots:
    void lightSchemeTones();
    void darkSchemeTones();
    void huePreserved();
    void deterministic();
    void degenerateSeedsStayValid();
    void oklabRoundTrip();
};

static double hueOf(const QColor &c)
{
    const OklabColor o = oklabFromQColor(c);
    return std::atan2(o.b, o.a);
}

static double hueDiff(double h1, double h2)
{
    double d = std::abs(h1 - h2);
    if (d > M_PI)
        d = 2.0 * M_PI - d;
    return d;
}

void TestMaterialPalette::lightSchemeTones()
{
    const MaterialScheme s = materialSchemeFromSeed(QColor("#E46962"), false);
    QVERIFY(s.primary.isValid());
    QVERIFY(s.background.isValid());
    // Light scheme: near-white background, near-black text, white on-primary.
    QVERIFY(qGray(s.background.rgb()) > 230);
    QVERIFY(qGray(s.onBackground.rgb()) < 60);
    QVERIFY(qGray(s.onPrimary.rgb()) > 240);
    // Container sits between primary and on-primary in lightness.
    QVERIFY(qGray(s.primaryContainer.rgb()) > qGray(s.primary.rgb()));
    // Cards sit on a container slightly darker than the page background.
    QVERIFY(s.surfaceContainer.isValid());
    QVERIFY(qGray(s.surfaceContainer.rgb()) < qGray(s.background.rgb()));
    QVERIFY(qGray(s.surfaceContainer.rgb()) > qGray(s.onBackground.rgb()));
}

void TestMaterialPalette::darkSchemeTones()
{
    const MaterialScheme s = materialSchemeFromSeed(QColor("#E46962"), true);
    QVERIFY(qGray(s.background.rgb()) < 40);
    QVERIFY(qGray(s.onBackground.rgb()) > 200);
    // Dark scheme: primary is light, its container dark.
    QVERIFY(qGray(s.primary.rgb()) > qGray(s.primaryContainer.rgb()));
    QVERIFY(qGray(s.onPrimary.rgb()) < 60);
    // Cards sit on a container slightly lighter than the page background.
    QVERIFY(s.surfaceContainer.isValid());
    QVERIFY(qGray(s.surfaceContainer.rgb()) > qGray(s.background.rgb()));
    QVERIFY(qGray(s.surfaceContainer.rgb()) < qGray(s.onBackground.rgb()));
}

void TestMaterialPalette::huePreserved()
{
    const QColor seed("#3D8B37"); // green
    const MaterialScheme s = materialSchemeFromSeed(seed, false);
    const double diff = hueDiff(hueOf(seed), hueOf(s.primary));
    QVERIFY2(diff < 15.0 * M_PI / 180.0, qPrintable(QString("hue diff %1 deg").arg(diff * 180.0 / M_PI)));
}

void TestMaterialPalette::deterministic()
{
    const QColor seed("#7C4DFF");
    const MaterialScheme a = materialSchemeFromSeed(seed, true);
    const MaterialScheme b = materialSchemeFromSeed(seed, true);
    QCOMPARE(a.primary, b.primary);
    QCOMPARE(a.background, b.background);
    QCOMPARE(a.surfaceVariant, b.surfaceVariant);
    QCOMPARE(a.surfaceContainer, b.surfaceContainer);
}

void TestMaterialPalette::degenerateSeedsStayValid()
{
    const QList<QColor> seeds = {QColor("#000000"), QColor("#FFFFFF"), QColor("#808080"), QColor("#FF00FF")};
    for (const QColor &seed : seeds) {
        for (const bool dark : {false, true}) {
            const MaterialScheme s = materialSchemeFromSeed(seed, dark);
            QVERIFY2(s.primary.isValid(), qPrintable(seed.name()));
            QVERIFY2(s.background.isValid(), qPrintable(seed.name()));
            QVERIFY2(s.onBackground.isValid(), qPrintable(seed.name()));
            QVERIFY2(s.surfaceVariant.isValid(), qPrintable(seed.name()));
            QVERIFY2(s.surfaceContainer.isValid(), qPrintable(seed.name()));
            QVERIFY2(s.outline.isValid(), qPrintable(seed.name()));
            if (!dark)
                QVERIFY2(qGray(s.background.rgb()) > 230, qPrintable(seed.name()));
            else
                QVERIFY2(qGray(s.background.rgb()) < 40, qPrintable(seed.name()));
        }
    }
}

void TestMaterialPalette::oklabRoundTrip()
{
    const QList<QColor> colors = {QColor("#E46962"), QColor("#3D8B37"), QColor("#7C4DFF"),
                                  QColor("#123456"), QColor("#F0F0F0"), QColor("#000000")};
    for (const QColor &c : colors) {
        const OklabColor o = oklabFromQColor(c);
        const QColor back = qColorFromOklab(o);
        QVERIFY2(qAbs(back.red() - c.red()) <= 2, qPrintable(c.name()));
        QVERIFY2(qAbs(back.green() - c.green()) <= 2, qPrintable(c.name()));
        QVERIFY2(qAbs(back.blue() - c.blue()) <= 2, qPrintable(c.name()));
    }
}

QTEST_MAIN(TestMaterialPalette)
#include "test_materialpalette.moc"
