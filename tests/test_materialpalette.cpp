#include <QtTest>

#include <algorithm>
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
    void systemRolesMapToMaterialTones();
    void systemRolesSurviveInvertedVendorScale();
    void systemRolesFallBackToSeed();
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

// Stands in for android.R.color's dynamic tones. Measured on a Galaxy A32
// (API 33): the number runs the opposite way to Material 3 — 0 is white, 1000 is
// black — because it is (100 - M3 tone) * 10. `inverted` simulates a vendor
// overlay that numbers the scale the Material 3 way round instead.
static uint32_t fakeAndroidTone(const char *tone, bool inverted)
{
    const QString name = QString::fromLatin1(tone);
    const int cut = name.lastIndexOf(QLatin1Char('_'));
    bool ok = false;
    const int number = name.mid(cut + 1).toInt(&ok);
    if (!ok)
        return 0;
    const int step = std::clamp(number, 0, 1000) * 255 / 1000;
    const int v = inverted ? step : 255 - step;
    if (name.startsWith(QLatin1String("system_accent")))
        return QColor::fromRgb(v, qMax(0, v - 10), qMax(0, v - 20)).rgba();
    return QColor::fromRgb(v, v, v).rgba();
}

void TestMaterialPalette::systemRolesMapToMaterialTones()
{
    const QColor seed("#E46962");
    const MaterialScheme dark = materialSchemeFromAndroidSystemColors(
        seed, true, [](const char *t) { return fakeAndroidTone(t, false); });
    const MaterialScheme light = materialSchemeFromAndroidSystemColors(
        seed, false, [](const char *t) { return fakeAndroidTone(t, false); });

    // Dark scheme: surface from neutral1_100, text from neutral1_900.
    QVERIFY(qGray(dark.surface.rgb()) < 60);
    QVERIFY(qGray(dark.onSurface.rgb()) > 200);
    // Primary is the accent: tone 80 in the dark scheme, tone 40 in the light one.
    QVERIFY(qGray(dark.primary.rgb()) > qGray(light.primary.rgb()));
    QVERIFY(qGray(light.primary.rgb()) < 200);
    // Cards stay between the page and its text in both modes.
    QVERIFY(qGray(dark.surfaceContainer.rgb()) > qGray(dark.surface.rgb()));
    QVERIFY(qGray(dark.surfaceContainer.rgb()) < qGray(dark.onSurface.rgb()));
    QVERIFY(qGray(light.surfaceContainer.rgb()) < qGray(light.surface.rgb()));
    QVERIFY(qGray(light.surfaceContainer.rgb()) > qGray(light.onSurface.rgb()));
    // The variant palette is used for outlines and secondary text.
    QVERIFY(qGray(dark.outline.rgb()) > qGray(dark.surface.rgb()));
    QVERIFY(qGray(dark.onSurfaceVariant.rgb()) > qGray(dark.outline.rgb()));
}

void TestMaterialPalette::systemRolesSurviveInvertedVendorScale()
{
    const QColor seed("#E46962");
    for (const bool dark : {false, true}) {
        const MaterialScheme flipped = materialSchemeFromAndroidSystemColors(
            seed, dark, [](const char *t) { return fakeAndroidTone(t, true); });
        // Polarity is what matters: text must contrast its surface either way,
        // and the surface must sit on the light/dark end its mode asks for.
        if (dark) {
            QVERIFY2(qGray(flipped.surface.rgb()) < 60, "dark surface");
            QVERIFY(qGray(flipped.onSurface.rgb()) > 200);
        } else {
            QVERIFY2(qGray(flipped.surface.rgb()) > 200, "light surface");
            QVERIFY(qGray(flipped.onSurface.rgb()) < 60);
        }
    }
}

void TestMaterialPalette::systemRolesFallBackToSeed()
{
    const QColor seed("#7C4DFF");
    for (const bool dark : {false, true}) {
        const MaterialScheme s = materialSchemeFromAndroidSystemColors(
            seed, dark, [](const char *) { return 0u; });
        const MaterialScheme derived = materialSchemeFromSeed(seed, dark);
        QCOMPARE(s.primary, derived.primary);
        QCOMPARE(s.surface, derived.surface);
        QCOMPARE(s.onSurface, derived.onSurface);
        QVERIFY(s.surfaceContainer.isValid());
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
