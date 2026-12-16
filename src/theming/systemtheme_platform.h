#pragma once

#include <QColor>

#include "materialpalette.h"

class QuesterSchemeWatcher;

// Per-platform system theme source. Implemented by systemtheme_android.cpp
// (JNI: wallpaper colors + night mode) on Android, by systemtheme_apple.cpp
// (PureDarwin/macOS global preferences) and systemtheme_linux.cpp (the
// freedesktop settings portal) on desktop, and by systemtheme_stub.cpp where
// neither exists.

// Fills `seed` with the system's dynamic-color seed (wallpaper primary color)
// and `dark` with the system night mode. Returns false when the platform
// has no dynamic theme (desktop/macOS) — callers then keep their own theme.
bool questerPlatformTheme(QColor &seed, bool &dark);

// Fills `scheme` from the platform's own dynamic palette (Android 12+ system
// colors). Returns false when the platform exposes none, in which case callers
// derive a scheme from the seed with materialSchemeFromSeed().
bool questerPlatformScheme(const QColor &seed, bool dark, MaterialScheme &scheme);

// Tints the OS system bars (status/navigation) to match the app surface.
// No-op off Android.
void questerApplySystemBars(const QColor &barColor, bool dark);

// The desktop's light/dark preference. Fills `dark` and returns true when the
// platform exposes one (PureDarwin: the global AppleInterfaceStyle /
// AppleInterfaceStyleSwitchesAutomatically pair; Linux: the portal's
// color-scheme). Returns false when it does not, leaving `dark` untouched so
// callers keep today's always-dark behavior.
bool questerPlatformColorSchemeDark(bool &dark);

// The desktop's accent colour (PureDarwin: AppleAccentColor index, overridden
// by the PDThemeAccentColor theme string; Linux: the portal's accent-color).
// Returns false when the platform exposes none.
bool questerPlatformAccentColor(QColor &accent);

// Applies the platform's own light/dark surface colours to the application
// palette, so framework chrome that reads QPalette follows the desktop.
// No-op where the platform theme already owns the palette (Linux/KDE).
void questerApplySystemPalette(bool dark, const QColor &accent);

// Cheap gate for the change signals a platform emits repeatedly (a poll timer,
// a broadcast that carries no detail): false means "nothing we read could have
// changed, skip the refresh". PureDarwin stats the global-domain plist its CF
// reads for the appearance keys; platforms with a real event always return true.
bool questerPlatformAppearanceMayHaveChanged();

// Live appearance-change source, or nullptr when the platform has none. The
// caller owns the returned object; it emits
// QuesterSchemeWatcher::mightHaveChanged() on the creating thread.
QuesterSchemeWatcher *questerPlatformSchemeWatcher();
