#pragma once

#include <QColor>

// Per-platform system theme source. Implemented by systemtheme_android.cpp
// (JNI: wallpaper colors + night mode) on Android and by systemtheme_stub.cpp
// everywhere else.

// Fills `seed` with the system's dynamic-color seed (wallpaper primary color)
// and `dark` with the system night mode. Returns false when the platform
// has no dynamic theme (desktop/macOS) — callers then keep their own theme.
bool questerPlatformTheme(QColor &seed, bool &dark);

// Tints the OS system bars (status/navigation) to match the app surface.
// No-op off Android.
void questerApplySystemBars(const QColor &barColor, bool dark);
