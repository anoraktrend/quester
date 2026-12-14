# Android theme from the system's own Material You colors — design

Date: 2026-12-13
Status: implemented
Supersedes: the palette-derivation half of
`docs/superpowers/specs/2026-12-08-material-you-android-design.md`

## Intent

On Android, Quester should look like the phone: the wallpaper's Material You
colors, in whichever light/dark variant the system is in. Neutral tones for
backgrounds and surfaces, the accent palette for highlights. Desktop and macOS
keep their Kirigami theme untouched.

## What changed

The 2026-12-08 design derived a Material 3 tonal scheme in C++ from one color —
`WallpaperManager.getWallpaperColors(FLAG_SYSTEM).getPrimaryColor()` — run
through an OKLab tone-mapping table (`materialpalette.cpp`). That produced a
plausible Material You look, but it was Quester's *guess* at the system palette:
Samsung's own surfaces, accents and neutral steps were never consulted, so the
app sat next to a themed system UI rather than matching it.

Android 12+ (API 31) already computes that palette and publishes it as 65
framework color resources — `android.R.color.system_accent1_*`,
`system_accent2_*`, `system_accent3_*`, `system_neutral1_*`, `system_neutral2_*`,
in tones 0/10/50/100/200/300/400/500/600/700/800/900/1000. Reading them is what
this change does. The derived scheme stays as the fallback.

## Design

**Read.** `systemtheme_android.cpp` resolves a resource name at runtime with
`env->FindClass("android/R$color")` + `GetStaticFieldID` +
`Context.getColor(resId)`. `getIdentifier()` was avoided because the field lookup
is the same thing with one less cache, and both are guarded: an absent name
pre-31, or an OEM image with a partial set, clears the JNI exception and yields
nothing rather than crashing. The **activity's** context is used, not the
application's — its resources carry the current configuration, so `getColor()`
returns the palette in effect now, including the system's own light/dark choice.

Do not trust `android.graphics.Color.red()/green()/blue()`: on the SM-A326U that
throws `NoSuchMethodError`. `toArgb()` works (that is the older bug this file
already carried a workaround for), and `getColor(int)` returns a packed ARGB
directly, so no color-object round-trip is needed at all.

**Map.** `materialSchemeFromAndroidSystemColors()` in `materialpalette.cpp` owns
the role table, not the JNI file, so it is unit-testable on the desktop:

| Material 3 role | light | dark |
|---|---|---|
| primary, secondary | `accent1_400`, `accent2_400` | `accent1_800`, `accent2_800` |
| onPrimary, onSecondary | `accent1_1000`, `accent2_1000` | `accent1_100`, `accent2_100` |
| primaryContainer, secondaryContainer | `accent1_900`, `accent2_900` | `accent1_300`, `accent2_300` |
| onPrimaryContainer, onSecondaryContainer | `accent1_100`, `accent2_100` | `accent1_900`, `accent2_900` |
| background, surface | `neutral1_1000` | `neutral1_100` |
| onBackground, onSurface | `neutral1_100` | `neutral1_900` |
| surfaceVariant | `neutral2_900` | `neutral2_300` |
| onSurfaceVariant | `neutral2_300` | `neutral2_800` |
| outline | `neutral2_500` | `neutral2_600` |

Android's tone number is the Material 3 tone times 10 on a 0 = black to
1000 = white scale, and the resource values are absolute — night mode does not
swap them — hence the explicit light and dark name per role. `surfaceContainer`
(card) has no system tone, so it is one step of OKLab lightness off `surface`.

**Verify, do not assume.** That tone convention is documented inconsistently
enough (and an OEM RRO is free to invert it) that the assembled scheme is checked
against the property that actually matters — text must contrast its surface with
the polarity the mode asks for. If it does not, the table is rebuilt with the
tone direction flipped, and only kept if that fixes the contrast. Guessing wrong
here is white-on-white text, and no log line fixes that on a phone the user is
holding.

**Fall back per role.** Any tone the device will not give is taken from
`materialSchemeFromSeed()` instead, so a partial palette still yields a complete,
internally consistent scheme. `SystemTheme::applyScheme()` prefers
`questerPlatformScheme()` and only calls the derivation when the platform reports
nothing; the platform check also logs the raw grays of a handful of tones once,
which is how the table gets audited on a new device.

## Untouched

`materialpalette.{h,cpp}`'s OKLab derivation and its tests stay — it is the
fallback and the only path on API < 31. `SystemTheme`'s QML surface is unchanged
(`backgroundColor`, `viewBackgroundColor`, `cardBackgroundColor`, …), so every
QML binding in `qml/main.qml`, `SettingsView.qml` and `WrappedView.qml` picks the
new palette up without edits. The status/navigation bar tinting is unchanged.
