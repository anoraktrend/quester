// Platforms with no system appearance source (Windows and anything else that
// is neither Android, Apple nor desktop Linux): the stub reports "unknown"
// everywhere so QML keeps today's dark fallback palette.
// Compiled only when ANDROID, APPLE and desktop Linux are all unset (see
// CMakeLists.txt).

#if !defined(Q_OS_ANDROID) && !defined(__APPLE__) && !(defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID))

#include "systemtheme_platform.h"
#include "systemtheme_watcher.h"

bool questerPlatformTheme(QColor &, bool &)
{
    return false;
}

bool questerPlatformScheme(const QColor &, bool, MaterialScheme &)
{
    return false;
}

void questerApplySystemBars(const QColor &, bool)
{
}

bool questerPlatformAppearanceMayHaveChanged()
{
    // The change source here is an event, not a poll: every signal counts.
    return true;
}

bool questerPlatformColorSchemeDark(bool &)
{
    return false;
}

bool questerPlatformAccentColor(QColor &)
{
    return false;
}

void questerApplySystemPalette(bool, const QColor &)
{
}

QuesterSchemeWatcher *questerPlatformSchemeWatcher()
{
    return nullptr;
}

#endif // !ANDROID && !APPLE && !desktop Linux
