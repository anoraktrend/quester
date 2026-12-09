# Material You system theming on Android — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Android, Quester follows the phone's wallpaper (Material You dynamic color) and light/dark mode; desktop/macOS unchanged.

**Architecture:** Pure-C++ OKLab tonal palette (`src/theming/materialpalette.*`, unit-tested on desktop) fed by an Android-only JNI reader (`systemtheme_android.cpp`, CMake-gated) of `WallpaperManager` colors + night mode; a `SystemTheme` QML singleton exposes the scheme and also sets the QPalette so `Kirigami.Theme` follows; `main.qml` rebinds its `theme*` properties to it when available.

**Tech Stack:** C++23, Qt6 (Core/Gui/Qml/Quick), QJniObject (QtCore on Android), CMake, Qt Test. No new dependencies.

**Spec:** `docs/superpowers/specs/2026-12-08-material-you-android-design.md`

## Global Constraints

- Desktop and macOS builds must be byte-for-byte behaviorally unchanged (`SystemTheme.available == false` there; no palette mutation off Android).
- Android toolchain targets API 28; `WallpaperColors` (API 27) needs no version guard, but every JNI call is exception-checked.
- JNI code lives only in `systemtheme_android.cpp`, which CMake adds solely when `ANDROID` — the desktop build never compiles it.
- Follow existing patterns: singletons via `qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, ...)` in `src/main.cpp`; tests via Qt Test in `tests/`.

## Review Focus

1. JNI signature mistakes (wrong class/method names) — caught by mock-header `-fsyntax-only` check of `systemtheme_android.cpp` on desktop, since the desktop build can't compile it.
2. Out-of-gamut OKLab→sRGB conversions producing invalid colors — pinned by palette tests with vivid/black/white seeds.
3. Wallpaper change while backgrounded — covered by refresh on `applicationStateChanged == ApplicationActive`; test = code inspection + manual `refresh()` invokable.
4. Palette applied before QML loads (flash of wrong theme) — refresh happens in `SystemTheme` constructor + on engine `objectCreated`.
5. `Kirigami.Theme` consumers bypassing `theme*` props — grep audit of `qml/` for `Kirigami.Theme` (only `VisualizerView.qml:87`, covered via QPalette).

---

### Task 1: Material 3 tonal palette math (pure C++, testable)

**Files:**
- Create: `src/theming/materialpalette.h`
- Create: `src/theming/materialpalette.cpp`
- Create: `tests/test_materialpalette.cpp`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `struct MaterialScheme { QColor primary, onPrimary, primaryContainer, onPrimaryContainer, secondary, onSecondary, secondaryContainer, onSecondaryContainer, background, surface, surfaceVariant, onBackground, onSurface, outline; };` and `MaterialScheme materialSchemeFromSeed(const QColor &seed, bool dark);` plus OKLab helpers `oklabFromQColor(QColor)` / `qColorFromOklab(double L, double a, double b)` exposed for tests.

- [ ] **Step 1: Write the failing test** `tests/test_materialpalette.cpp` (Qt Test, `QTEST_GUILESS_MAIN` won't work — needs Gui for QColor; use `QTEST_MAIN` with QGuiApplication via `QTEST_GUILESS_MAIN`? No: use `QTEST_MAIN` which for widgets… simplest: `QTEST_GUILESS_MAIN` does NOT link Gui QColor usage fine? QColor is in QtGui — link Qt6::Gui and use a main with QGuiApplication). Assertions:
  - light scheme from seed `#D0BCFF`-ish red `#FF0000`: `qGray(background) > 230`, `qGray(onBackground) < 60`, `qGray(onPrimary) > 240`;
  - dark scheme: `qGray(background) < 40`, `qGray(onBackground) > 200`, `qGray(primary) > qGray(primaryContainer)`;
  - hue preservation: OKLab hue angle of `primary` within 15° of seed hue (light scheme);
  - determinism: two calls equal; black seed `#000000` and white seed `#FFFFFF` produce valid, in-gamut colors (all channels 0..255 — trivially true — so assert `isValid()` and that OKLab round-trip L of background is within 0.05 of target tone);
- [ ] **Step 2: Run test, verify it fails** (file doesn't exist yet): `cmake --build build --target test_materialpalette` fails to configure → add CMake entry first, then `ctest` shows missing/failing test.
- [ ] **Step 3: Implement `materialpalette.{h,cpp}`** — sRGB↔linear↔OKLab matrices (standard OKLab), `tone(hue, chroma, L)` with chroma-reduction gamut clamp, scheme per the tone table in the spec.
- [ ] **Step 4: Run `ctest -R materialpalette --output-on-failure` in `build/` until green.**
- [ ] **Step 5: Commit** `git add src/theming tests docs && git commit -m "feat(theming): Material 3 tonal palette from seed color + tests"`

### Task 2: `SystemTheme` singleton (platform-neutral part)

**Files:**
- Create: `src/theming/systemtheme_platform.h` — declares `bool questerPlatformTheme(QColor &seed, bool &dark);` and `void questerApplySystemBars(const QColor &barColor, bool dark);`
- Create: `src/theming/systemtheme.h` / `systemtheme.cpp` — QObject with Q_PROPERTYs `available, dark, seedColor, backgroundColor, viewBackgroundColor, alternateBackgroundColor, highlightColor, textColor, highlightedTextColor, buttonBackgroundColor` (NOTIFY `paletteChanged`/`availableChanged`), `Q_INVOKABLE refresh()`; `refresh()` calls `questerPlatformTheme`, and when it returns true and values changed: store scheme, call `qApp->setPalette(...)` (Window/WindowText/Base/Text/Button/ButtonText/Highlight/HighlightedText from scheme), `questerApplySystemBars(surface, dark)`, emit `paletteChanged`.
- Create: `src/theming/systemtheme_stub.cpp` — `#if !defined(Q_OS_ANDROID)`: `questerPlatformTheme` returns false; `questerApplySystemBars` no-op.

**Interfaces:**
- Consumes: `materialSchemeFromSeed` from Task 1; `questerPlatformTheme`/`questerApplySystemBars` from Task 3.
- Produces: `SystemTheme` class registered in Task 4; getters used by `main.qml` in Task 5.

- [ ] **Step 1: Implement `systemtheme.h/.cpp` + `systemtheme_platform.h` + `systemtheme_stub.cpp`.**
- [ ] **Step 2: Wire into build**: add the three files to `qt_add_executable(quester ...)` in `CMakeLists.txt`, add `src/theming` to its `target_include_directories`, and `if(ANDROID) target_sources(quester PRIVATE src/theming/systemtheme_android.cpp) else() target_sources(quester PRIVATE src/theming/systemtheme_stub.cpp) endif()`.
- [ ] **Step 3: Build desktop**: `cmake --build build` — must compile clean (stub path).
- [ ] **Step 4: Commit** `git commit -m "feat(theming): SystemTheme QML singleton with palette application"`

### Task 3: Android JNI reader

**Files:**
- Create: `src/theming/systemtheme_android.cpp` (no `#ifdef` — CMake-gated)

**Interfaces:**
- Implements `questerPlatformTheme(QColor &seed, bool &dark)` and `questerApplySystemBars(const QColor &barColor, bool dark)` from `systemtheme_platform.h`.
- Uses `QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;")`, `WallpaperManager.getInstance(...).getWallpaperColors(1)` (FLAG_SYSTEM), `getPrimaryColor()` → `red()/green()/blue()/alpha()` `"()I"`, night mode via `activity.getResources().getConfiguration()` field `uiMode` (`(uiMode & 0x30) == 0x20`), fallback seed `0xFF6750A4`.
- `questerApplySystemBars`: `activity.getWindow()` → `setStatusBarColor(I)`, `setNavigationBarColor(I)`; on `Build$VERSION.SDK_INT >= 30`, `getInsetsController().setSystemBarsAppearance(II)` with `(dark ? 0 : 24, 24)` (LIGHT_STATUS_BARS|LIGHT_NAVIGATION_BARS).
- Every call wrapped in `QJniEnvironment` `ExceptionCheck()`/`ExceptionClear()`; invalid objects → fallback.

- [ ] **Step 1: Write `systemtheme_android.cpp`.**
- [ ] **Step 2: Syntax-check on desktop with mock JNI headers** (desktop Qt lacks QJniObject): create `/tmp/opencode/qjni-mock/QJniObject` + `QJniEnvironment` minimal class mock, then `g++ -std=c++23 -fsyntax-only -I/tmp/opencode/qjni-mock -Isrc -Isrc/theming $(pkg-config-ish Qt6 include flags from build/compile_commands.json) src/theming/systemtheme_android.cpp` — must pass with zero errors.
- [ ] **Step 3: Commit** `git commit -m "feat(android): read wallpaper colors + night mode via JNI, tint system bars"`

### Task 4: Wire singleton into `main.cpp`

**Files:**
- Modify: `src/main.cpp`

- [ ] **Step 1:** `#include "theming/systemtheme.h"`, create `SystemTheme systemTheme;` next to the other backend objects, register `qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "SystemTheme", &systemTheme);` with the other singleton registrations, connect `&app, &QGuiApplication::applicationStateChanged` → `refresh()` when `Qt::ApplicationActive`, and a one-shot `refresh()` on `engine.objectCreated`.
- [ ] **Step 2:** `cmake --build build` clean.
- [ ] **Step 3: Commit** `git commit -m "feat: register SystemTheme singleton, refresh on app resume"`

### Task 5: QML theming

**Files:**
- Modify: `qml/main.qml`
- Modify: `qml/VisualizerView.qml` (only if needed — audit `Kirigami.Theme` uses)

- [ ] **Step 1:** Rebind the seven `theme*` properties in `main.qml` to `SystemTheme.available ? SystemTheme.<prop> : (Kirigami.Theme.<old> || "<old fallback>")`.
- [ ] **Step 2:** Remove the leftover `DBG` `console.log` lines from the uncommitted window-size change (keep the Android `Screen.availableWidth/Height` sizing).
- [ ] **Step 3:** Verify `qml/VisualizerView.qml:87` (`Kirigami.Theme.highlightColor/textColor`) is covered via the QPalette set in Task 2 — no edit expected; confirm by reading.
- [ ] **Step 4:** `cmake --build build` (qmlcachegen compiles QML — catches syntax errors).
- [ ] **Step 5: Commit** `git commit -m "feat(qml): follow SystemTheme (Material You) on Android"`

### Task 6: Full verification

- [ ] **Step 1:** `cmake --build build && ctest --test-dir build --output-on-failure` — all tests pass.
- [ ] **Step 2:** Re-run the Task 3 mock syntax check.
- [ ] **Step 3:** If the Craft Android container is reachable (`~/craft-kde-android`, docker image `invent-registry.kde.org/sysadmin/ci-images/android-qt611`), build the APK target to prove the JNI TU compiles for Android; otherwise note it as unverified-on-device.
- [ ] **Step 4:** Final commit if anything remains; summarize.
