// Non-Android platforms have no wallpaper/night-mode source: the stub keeps
// SystemTheme.available == false so QML falls back to Kirigami.Theme.
// Compiled only when ANDROID is not set (see CMakeLists.txt).

#if !defined(Q_OS_ANDROID)

#include "systemtheme_platform.h"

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

#endif // !Q_OS_ANDROID
