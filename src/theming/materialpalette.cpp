#include "materialpalette.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;

double srgbToLinear(double c)
{
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double linearToSrgb(double c)
{
    return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

struct LinearRgb {
    double r, g, b;
};

// OKLab -> linear sRGB (may leave the [0,1] gamut for vivid colors).
LinearRgb linearFromOklab(double l, double a, double b)
{
    const double l_ = l + 0.3963377774 * a + 0.2158037573 * b;
    const double m_ = l - 0.1055613458 * a - 0.0638541728 * b;
    const double s_ = l - 0.0894841775 * a - 1.2914855480 * b;
    const double L = l_ * l_ * l_;
    const double M = m_ * m_ * m_;
    const double S = s_ * s_ * s_;
    return {
        4.0767416621 * L - 3.3077115913 * M + 0.2309699292 * S,
        -1.2684380046 * L + 2.6097574011 * M - 0.3413193965 * S,
        -0.0041960863 * L - 0.7034186147 * M + 1.7076147010 * S,
    };
}

bool inGamut(const LinearRgb &c)
{
    constexpr double eps = 0.001;
    return c.r >= -eps && c.r <= 1.0 + eps && c.g >= -eps && c.g <= 1.0 + eps && c.b >= -eps && c.b <= 1.0 + eps;
}

QColor toQColor(const LinearRgb &c)
{
    const auto channel = [](double v) {
        const double s = linearToSrgb(std::clamp(v, 0.0, 1.0)) * 255.0;
        return static_cast<int>(std::lround(std::clamp(s, 0.0, 255.0)));
    };
    return QColor(channel(c.r), channel(c.g), channel(c.b));
}

} // namespace

OklabColor oklabFromQColor(const QColor &color)
{
    const double r = srgbToLinear(color.redF());
    const double g = srgbToLinear(color.greenF());
    const double b = srgbToLinear(color.blueF());
    const double l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
    const double m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
    const double s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;
    const double l_ = std::cbrt(l);
    const double m_ = std::cbrt(m);
    const double s_ = std::cbrt(s);
    return {
        0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
        1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
        0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_,
    };
}

QColor qColorFromOklab(double l, double a, double b)
{
    l = std::clamp(l, 0.0, 1.0);
    // Vivid OKLab colors can sit outside sRGB; walk chroma down until the
    // color fits (this is what HCT's gamut mapping approximates).
    const double chroma = std::hypot(a, b);
    const double hue = chroma > 1e-9 ? std::atan2(b, a) : 0.0;
    for (int i = 0; i <= 60; ++i) {
        const double c = chroma * std::pow(0.9, i);
        const LinearRgb rgb = linearFromOklab(l, c * std::cos(hue), c * std::sin(hue));
        if (inGamut(rgb))
            return toQColor(rgb);
    }
    // Never out of gamut at zero chroma; fall back to plain gray.
    return toQColor(linearFromOklab(l, 0.0, 0.0));
}

QColor qColorFromOklab(const OklabColor &oklab)
{
    return qColorFromOklab(oklab.l, oklab.a, oklab.b);
}

QColor materialTone(const QColor &seed, double tone, double chromaScale, double fixedChroma)
{
    const OklabColor s = oklabFromQColor(seed);
    const double hue = std::atan2(s.b, s.a);
    const double seedChroma = std::hypot(s.a, s.b);
    const double chroma = fixedChroma >= 0.0
        ? fixedChroma
        : std::min(seedChroma * chromaScale, 0.30); // cap neon chroma
    return qColorFromOklab(std::clamp(tone, 0.0, 1.0), chroma * std::cos(hue), chroma * std::sin(hue));
}

MaterialScheme materialSchemeFromSeed(const QColor &seed, bool dark)
{
    // Material 3 scheme tones (HCT tone ~= OKLab L here).
    const double primaryTone = dark ? 0.80 : 0.40;
    const double onPrimaryTone = dark ? 0.20 : 1.00;
    const double containerTone = dark ? 0.30 : 0.90;
    const double onContainerTone = dark ? 0.90 : 0.10;
    const double surfaceTone = dark ? 0.06 : 0.985;
    const double onSurfaceTone = dark ? 0.90 : 0.10;
    const double surfaceVariantTone = dark ? 0.30 : 0.90;
    const double outlineTone = dark ? 0.80 : 0.60;
    const double neutralChroma = dark ? 0.008 : 0.006;
    const double neutralVariantChroma = dark ? 0.030 : 0.018;

    MaterialScheme scheme;
    scheme.primary = materialTone(seed, primaryTone, 1.0);
    scheme.onPrimary = materialTone(seed, onPrimaryTone, 0.0, 0.0);
    scheme.primaryContainer = materialTone(seed, containerTone, 1.0);
    scheme.onPrimaryContainer = materialTone(seed, onContainerTone, 0.0, 0.0);
    scheme.secondary = materialTone(seed, primaryTone, 0.5);
    scheme.onSecondary = materialTone(seed, onPrimaryTone, 0.0, 0.0);
    scheme.secondaryContainer = materialTone(seed, containerTone, 0.5);
    scheme.onSecondaryContainer = materialTone(seed, onContainerTone, 0.0, 0.0);
    scheme.background = materialTone(seed, surfaceTone, 0.0, neutralChroma);
    scheme.surface = scheme.background;
    scheme.surfaceVariant = materialTone(seed, surfaceVariantTone, 0.0, neutralVariantChroma);
    // Material 3 places cards on a surface container a step above the page
    // background (tone 12 in the dark scheme, 94 in the light one). The gap is
    // small on purpose; it only has to separate the card edge from the page
    // without turning into a second background.
    scheme.surfaceContainer = materialTone(seed, dark ? 0.12 : 0.94, 0.0, neutralChroma);
    scheme.onBackground = materialTone(seed, onSurfaceTone, 0.0, neutralChroma);
    scheme.onSurface = scheme.onBackground;
    scheme.onSurfaceVariant = materialTone(seed, dark ? 0.80 : 0.30, 0.0, neutralVariantChroma);
    scheme.outline = materialTone(seed, outlineTone, 0.0, neutralVariantChroma);
    Q_UNUSED(kPi)
    return scheme;
}

namespace {

// Material 3 role -> android.R.color dynamic tone name.
//
// Android's tone number runs the opposite way to Material 3's: measured on a
// Galaxy A32 (API 33), system_neutral1_0 is white (gray 255), _500 is mid
// (118) and _1000 is black (0), so number = (100 - M3 tone) * 10 and the tone
// sets are {0, 10, 50, 100, 200, ... 900, 1000}. The values are absolute — night
// mode does not swap them — so each role lists the light and the dark name.
struct RoleTones {
    const char *light;
    const char *dark;
};

enum Role {
    RolePrimary,
    RoleOnPrimary,
    RolePrimaryContainer,
    RoleOnPrimaryContainer,
    RoleSecondary,
    RoleOnSecondary,
    RoleSecondaryContainer,
    RoleOnSecondaryContainer,
    RoleBackground,
    RoleSurface,
    RoleSurfaceVariant,
    RoleOnBackground,
    RoleOnSurface,
    RoleOnSurfaceVariant,
    RoleOutline,
    RoleCount,
};

constexpr RoleTones kRoleTones[RoleCount] = {
    {"system_accent1_600", "system_accent1_200"},  // primary (accent)
    {"system_accent1_0", "system_accent1_800"},    // onPrimary
    {"system_accent1_100", "system_accent1_700"},  // primaryContainer
    {"system_accent1_900", "system_accent1_100"},  // onPrimaryContainer
    {"system_accent2_600", "system_accent2_200"},  // secondary
    {"system_accent2_0", "system_accent2_800"},    // onSecondary
    {"system_accent2_100", "system_accent2_700"},  // secondaryContainer
    {"system_accent2_900", "system_accent2_100"},  // onSecondaryContainer
    {"system_neutral1_10", "system_neutral1_900"},     // background
    {"system_neutral1_10", "system_neutral1_900"},     // surface
    {"system_neutral2_100", "system_neutral2_700"},    // surfaceVariant
    {"system_neutral1_900", "system_neutral1_100"},    // onBackground
    {"system_neutral1_900", "system_neutral1_100"},    // onSurface
    {"system_neutral2_700", "system_neutral2_200"},    // onSurfaceVariant
    {"system_neutral2_500", "system_neutral2_400"},    // outline
};

// Nudges a color's OKLab lightness without touching its hue or chroma — used
// for the card container, which sits a few tones above the page background and
// has no dedicated system tone of its own.
QColor shiftLightness(const QColor &color, double delta)
{
    const OklabColor o = oklabFromQColor(color);
    return qColorFromOklab(std::clamp(o.l + delta, 0.0, 1.0), o.a, o.b);
}

} // namespace

MaterialScheme materialSchemeFromAndroidSystemColors(const QColor &seed, bool dark,
                                                     const AndroidSystemColorResolver &resolve)
{
    // Anything the platform cannot supply (pre-31, an OEM that ships a partial
    // palette) keeps the wallpaper-derived tone rather than a stock color, so the
    // scheme stays internally consistent.
    const MaterialScheme derived = materialSchemeFromSeed(seed, dark);

    // Android's tone numbering follows the Material 3 tone times 10 (0 = black,
    // 1000 = white), so a dark scheme reads the high accent tones and the low
    // neutral ones. Not every vendor documents that consistently, and an OEM
    // overlay is free to invert it, so the resolved palette is checked against
    // the surface/text contrast it must produce and the table flipped if it does
    // not hold. Guessing wrong here means white-on-white text.
    const auto build = [&](const bool inverted) {
        const auto roleColor = [&](Role role) {
            const RoleTones &tones = kRoleTones[role];
            const char *name = (inverted ? !dark : dark) ? tones.dark : tones.light;
            const uint32_t argb = resolve(name);
            return argb ? QColor::fromRgba(static_cast<QRgb>(argb)) : QColor();
        };
        const auto pick = [&](Role role, const QColor &fallback) {
            const QColor color = roleColor(role);
            return color.isValid() ? color : fallback;
        };

        MaterialScheme scheme;
        scheme.primary = pick(RolePrimary, derived.primary);
        scheme.onPrimary = pick(RoleOnPrimary, derived.onPrimary);
        scheme.primaryContainer = pick(RolePrimaryContainer, derived.primaryContainer);
        scheme.onPrimaryContainer = pick(RoleOnPrimaryContainer, derived.onPrimaryContainer);
        scheme.secondary = pick(RoleSecondary, derived.secondary);
        scheme.onSecondary = pick(RoleOnSecondary, derived.onSecondary);
        scheme.secondaryContainer = pick(RoleSecondaryContainer, derived.secondaryContainer);
        scheme.onSecondaryContainer = pick(RoleOnSecondaryContainer, derived.onSecondaryContainer);
        scheme.background = pick(RoleBackground, derived.background);
        scheme.surface = pick(RoleSurface, derived.surface);
        scheme.surfaceVariant = pick(RoleSurfaceVariant, derived.surfaceVariant);
        scheme.onBackground = pick(RoleOnBackground, derived.onBackground);
        scheme.onSurface = pick(RoleOnSurface, derived.onSurface);
        scheme.onSurfaceVariant = pick(RoleOnSurfaceVariant, derived.onSurfaceVariant);
        scheme.outline = pick(RoleOutline, derived.outline);
        // Cards: one step of elevation above the page (Material 3 surface container).
        scheme.surfaceContainer = shiftLightness(scheme.surface, dark ? 0.06 : -0.045);
        return scheme;
    };

    const auto surfaceContrasts = [&](const MaterialScheme &s) {
        // Text has to sit on the surface with the polarity of the mode.
        const int surface = qGray(s.surface.rgb());
        const int text = qGray(s.onSurface.rgb());
        return dark ? surface + 32 < text : text + 32 < surface;
    };

    MaterialScheme scheme = build(false);
    if (!surfaceContrasts(scheme)) {
        const MaterialScheme flipped = build(true);
        if (surfaceContrasts(flipped))
            return flipped;
    }
    return scheme;
}
