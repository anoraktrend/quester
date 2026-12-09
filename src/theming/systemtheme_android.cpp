// Android-only translation unit (CMake adds it when ANDROID is set; the
// desktop build never compiles this file).
//
// Reads the phone's dynamic theme via JNI: the wallpaper's Material You
// colors (WallpaperManager.getWallpaperColors, API 27+ — the toolchain
// targets API 28, so no version guard is needed) and the night mode from
// the activity's Configuration.uiMode. Also tints the status/navigation
// bars. Every JNI call is exception-checked: an OEM quirk must never crash
// the app, it just falls back to the Material 3 baseline seed.

#include "systemtheme_platform.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>

namespace {

constexpr jint kFlagSystem = 1;             // WallpaperManager.FLAG_SYSTEM
constexpr jint kUiModeNightMask = 0x30;     // Configuration.UI_MODE_NIGHT_MASK
constexpr jint kUiModeNightYes = 0x20;      // Configuration.UI_MODE_NIGHT_YES
constexpr QRgb kFallbackSeed = 0xFF6750A4;  // Material 3 baseline purple

QJniObject androidActivity()
{
    return QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative",
                                              "activity", "()Landroid/app/Activity;");
}

// Clears a pending JNI exception so the next call starts clean.
// (QJniEnvironment is pointer-like: use operator->.)
void clearException(const char *what)
{
    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        qWarning("quester: JNI exception while reading %s — using fallback", what);
    }
}

QColor colorFromJniObject(const QJniObject &colorObj)
{
    if (!colorObj.isValid())
        return {};
    // android.graphics.Color.red()/green()/... instance methods do NOT exist
    // on all runtimes (NoSuchMethodError on the Samsung A32 / API 33), but
    // the instance method toArgb() does — extract the packed int from that.
    const jint argb = colorObj.callMethod<jint>("toArgb", "()I");
    clearException("Color.toArgb");
    return QColor::fromRgba(static_cast<QRgb>(argb));
}

} // namespace

bool questerPlatformTheme(QColor &seed, bool &dark)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        seed = QColor(kFallbackSeed);
        dark = true;
        return true;
    }

    // Night mode from the activity's own configuration (also honors the
    // per-app dark-mode override on Android 10+).
    dark = true;
    const QJniObject resources = activity.callObjectMethod(
        "getResources", "()Landroid/content/res/Resources;");
    if (resources.isValid()) {
        const QJniObject config = resources.callObjectMethod(
            "getConfiguration", "()Landroid/content/res/Configuration;");
        if (config.isValid()) {
            const jint uiMode = config.getField<jint>("uiMode");
            clearException("uiMode");
            dark = (uiMode & kUiModeNightMask) == kUiModeNightYes;
        }
    }
    clearException("configuration");

    // Wallpaper Material You colors.
    seed = QColor(kFallbackSeed);
    const QJniObject wallpaperManager = QJniObject::callStaticObjectMethod(
        "android/app/WallpaperManager", "getInstance",
        "(Landroid/content/Context;)Landroid/app/WallpaperManager;", activity.object<jobject>());
    clearException("WallpaperManager.getInstance");
    if (wallpaperManager.isValid()) {
        const QJniObject colors = wallpaperManager.callObjectMethod(
            "getWallpaperColors", "(I)Landroid/app/WallpaperColors;", kFlagSystem);
        clearException("getWallpaperColors");
        if (colors.isValid()) {
            const QJniObject primary = colors.callObjectMethod(
                "getPrimaryColor", "()Landroid/graphics/Color;");
            clearException("getPrimaryColor");
            const QColor c = colorFromJniObject(primary);
            if (c.isValid())
                seed = c;
        }
    }
    return true;
}

void questerApplySystemBars(const QColor &barColor, bool dark)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        return;
    }
    const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) {
        clearException("getWindow");
        return;
    }
    const jint argb = static_cast<jint>(barColor.rgba());
    window.callMethod<void>("setStatusBarColor", "(I)V", argb);
    window.callMethod<void>("setNavigationBarColor", "(I)V", argb);
    clearException("setBarColor");

    // Light system-bar icons on a light theme (WindowInsetsController, API 30+).
    const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
    clearException("SDK_INT");
    if (sdk >= 30) {
        const QJniObject controller = window.callObjectMethod(
            "getInsetsController", "()Landroid/view/WindowInsetsController;");
        if (controller.isValid()) {
            constexpr jint lightBars = 8 | 16; // APPEARANCE_LIGHT_STATUS_BARS | APPEARANCE_LIGHT_NAVIGATION_BARS
            controller.callMethod<void>("setSystemBarsAppearance", "(II)V",
                                        dark ? 0 : lightBars, lightBars);
            clearException("setSystemBarsAppearance");
        }
    }
}
