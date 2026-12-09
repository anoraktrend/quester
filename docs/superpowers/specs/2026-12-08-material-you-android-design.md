# Material You system theming on Android — Design

**Date:** 2026-12-08
**Status:** Approved (implemented in-session per "continue working" instruction)
**Scope:** Android build of Quester; desktop/macOS behavior unchanged

## Problem

On Android, Quester renders with hardcoded fallbacks (`qml/main.qml`:
`Kirigami.Theme.* || "#1a1a1a"` etc.). Kirigami's theme on Android does not
track the phone: it ignores the wallpaper (Material You dynamic color) and
the system light/dark mode. The app looks like a generic dark desktop app
on a phone whose theme may be light, or wallpaper-tinted.

## Goal

On Android only, the whole app follows the phone's theme:

- Accent/surface/text colors come from the system wallpaper (Material You
  dynamic color), re-queried when the app resumes or on demand.
- Light vs dark follows the system night mode.
- Desktop and macOS keep the current Kirigami behavior exactly.

## Non-goals

- A settings toggle (the request is "always follow the phone"; no opt-out).
- Live wallpaper-change callbacks while the app is in the background
  (Android exposes none to other apps; resume-time refresh covers it).
- Desktop dynamic color (no wallpaper source there).

## Decision

### Source of truth: Android `WallpaperManager` via JNI

`WallpaperManager.getWallpaperColors(FLAG_SYSTEM)` (API 27+; toolchain targets
API 28, so no version guard needed) returns primary/secondary/tertiary
`android.graphics.Color`. Night mode comes from the activity's
`Resources.getConfiguration().uiMode` night bits. Both are read through
`QJniObject` (QtCore, no extra module) in a new Android-only translation
unit, so the desktop build never sees JNI code.

### Palette: Material 3 tonal scheme from the seed, computed in OKLab

`src/theming/materialpalette.{h,cpp}` is pure C++/QtGui (no JNI), so it is
unit-testable on desktop:

- seed = wallpaper primary color; fallback seed `#6750A4` (Material 3
  baseline purple) when the system returns null colors.
- Convert seed to OKLab; build tonal palettes by keeping hue and setting
  OKLab L to the Material 3 tone and C to a scaled chroma:
  - a1 (primary): seed hue, full chroma (capped)
  - a2 (secondary): seed hue, ~half chroma
  - neutral / neutralVariant: seed hue, chroma 0.006 / 0.018
- Light scheme tones: primary 0.40, onPrimary 1.00, primaryContainer 0.90,
  onPrimaryContainer 0.10, background/surface (neutral) 0.985,
  surfaceVariant 0.90, onBackground/onSurface 0.10.
- Dark scheme tones: primary 0.80, onPrimary 0.20, primaryContainer 0.30,
  onPrimaryContainer 0.90, background/surface 0.06, surfaceVariant 0.30,
  onBackground/onSurface 0.90.
- Out-of-gamut results (vivid seeds) are pulled back by reducing chroma.

### Delivery to QML: `SystemTheme` singleton + QPalette

- `src/theming/systemtheme.{h,cpp}` (platform-neutral) exposes a
  `SystemTheme` singleton (`net.helltop.quester 1.0`) with `available`
  (true only on Android), `dark`, and color properties mirroring the names
  `main.qml` already uses: `backgroundColor`, `viewBackgroundColor`,
  `alternateBackgroundColor`, `highlightColor`, `textColor`,
  `highlightedTextColor`, `buttonBackgroundColor`, all with a single
  `paletteChanged` NOTIFY.
- It also sets the `QGuiApplication` palette from the scheme, so
  `Kirigami.Theme.*` (used directly in `VisualizerView.qml`) follows too.
- Status/navigation bar colors are set via JNI to the surface color, with
  light/dark system-bar icons on API 30+ (best effort, exceptions cleared).
- Refresh triggers: construction, engine `objectCreated`, and
  `applicationStateChanged == ApplicationActive` (covers wallpaper change
  while backgrounded), plus `Q_INVOKABLE refresh()`.

### QML wiring

`main.qml` rebinds its seven `theme*` properties:
`SystemTheme.available ? SystemTheme.x : (Kirigami.Theme.x || fallback)`.
Every existing consumer keeps working unchanged. `VisualizerView.qml` keeps
using `Kirigami.Theme` (now palette-driven on Android) — no change needed
there beyond what the palette already covers.

## Files

- Create: `src/theming/materialpalette.{h,cpp}` — OKLab + scheme math
- Create: `src/theming/systemtheme.{h,cpp}` — singleton, palette application
- Create: `src/theming/systemtheme_android.cpp` — JNI (CMake-gated on ANDROID)
- Create: `src/theming/systemtheme_stub.cpp` — non-Android stub
- Create: `src/theming/systemtheme_platform.h` — internal platform interface
- Modify: `src/main.cpp` — instantiate + `qmlRegisterSingletonInstance("SystemTheme")` + resume refresh
- Modify: `CMakeLists.txt`, `tests/CMakeLists.txt`
- Modify: `qml/main.qml` — rebind `theme*` properties; drop leftover DBG logs
- Create: `tests/test_materialpalette.cpp` — scheme invariants

## Edge cases

- Null `WallpaperColors` (no wallpaper / unsupported live wallpaper) →
  fallback seed, still follows night mode.
- JNI exceptions (OEM quirks) → `ExceptionCheck`/`ExceptionClear` around
  every call, fallback values.
- Vivid/out-of-gamut seeds → chroma reduction loop in OKLab→sRGB.
- Pure black/white seed → low chroma, palette stays valid (tested).
