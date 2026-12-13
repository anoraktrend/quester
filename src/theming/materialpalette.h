#pragma once

#include <QColor>

// A Material 3 dynamic-color scheme derived from a single seed color.
// All members are valid sRGB colors once produced by materialSchemeFromSeed.
struct MaterialScheme {
    QColor primary;
    QColor onPrimary;
    QColor primaryContainer;
    QColor onPrimaryContainer;
    QColor secondary;
    QColor onSecondary;
    QColor secondaryContainer;
    QColor onSecondaryContainer;
    QColor background;
    QColor surface;
    QColor surfaceVariant;
    // Slightly elevated surface used by cards/containers, so they stay visible
    // against the page background (surface == background in Material 3).
    QColor surfaceContainer;
    QColor onBackground;
    QColor onSurface;
    QColor outline;
};

// OKLab representation of a color: L in [0, 1], a/b roughly [-0.4, 0.4].
struct OklabColor {
    double l = 0.0;
    double a = 0.0;
    double b = 0.0;
};

// sRGB <-> OKLab conversions (Björn Ottosson's OKLab matrices).
OklabColor oklabFromQColor(const QColor &color);
QColor qColorFromOklab(double l, double a, double b);
QColor qColorFromOklab(const OklabColor &oklab);

// One tone of a tonal palette built from `seed`: the seed's hue with chroma
// scaled by `chromaScale` (or exactly `fixedChroma` when >= 0), at OKLab
// lightness `tone` (0..1). Out-of-gamut results are pulled back by reducing
// chroma until the color fits in sRGB.
QColor materialTone(const QColor &seed, double tone, double chromaScale, double fixedChroma = -1.0);

// Material 3 tonal scheme for a seed color. `dark` selects the dark scheme
// (Material You dark tones: primary 80, containers 30/90, surfaces 6).
MaterialScheme materialSchemeFromSeed(const QColor &seed, bool dark);
