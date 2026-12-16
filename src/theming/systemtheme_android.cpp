// Android-only translation unit (CMake adds it when ANDROID is set; the
// desktop build never compiles this file).
//
// Reads the phone's own dynamic theme via JNI. Android 12+ (API 31) computes the
// Monet palette from the wallpaper and publishes it as android.R.color
// system_accent1_* / system_accent2_* / system_neutral1_* / system_neutral2_*,
// which is what the system UI and Material 3 apps use — so Quester reads those
// instead of guessing a palette from a single wallpaper color. The wallpaper's
// primary color is still read, as the seed for a fallback scheme on API < 31 or
// on an OEM image that ships no dynamic colors, and for the bars. Night mode
// comes from the activity's Configuration.uiMode.
//
// Every JNI call is exception-checked: an OEM quirk must never crash the app, it
// just falls back to the derived Material 3 scheme.

#include "systemtheme_platform.h"
#include "systemtheme_watcher.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QSet>

namespace {

constexpr jint kFlagSystem = 1;             // WallpaperManager.FLAG_SYSTEM
constexpr jint kUiModeNightMask = 0x30;     // Configuration.UI_MODE_NIGHT_MASK
constexpr jint kUiModeNightYes = 0x20;      // Configuration.UI_MODE_NIGHT_YES
constexpr jint kApiDynamicColors = 31;      // Android 12: android.R.color system_* tones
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

// API level of the running system; 0 if the field could not be read (then no
// dynamic colors are assumed). Cached: this is called on every theme refresh.
int sdkLevel()
{
    static const int level = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
    clearException("SDK_INT");
    return level;
}

// Reads one dynamic tone from android.R.color (system_accent1_400, ...).
// Returns 0 when the name does not exist on this device: the tones arrived
// with Android 12 (API 31) and an OEM overlay may still ship a partial set.
uint32_t systemTone(const QJniObject &context, const char *name)
{
    QJniEnvironment env;
    const jclass rColor = env->FindClass("android/R$color");
    if (!rColor) {
        env->ExceptionClear();
        return 0;
    }
    const jfieldID field = env->GetStaticFieldID(rColor, name, "I");
    if (!field) {
        env->ExceptionClear();
        env->DeleteLocalRef(rColor);
        return 0;
    }
    const jint resId = env->GetStaticIntField(rColor, field);
    env->DeleteLocalRef(rColor);

    const jint color = context.callMethod<jint>("getColor", "(I)I", resId);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return 0;
    }
    return static_cast<uint32_t>(color);
}

// Night mode from the activity's own configuration (also honors the
// per-app dark-mode override on Android 10+). False when the activity is not
// reachable yet (before the first window).
bool readNightMode(bool &dark)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        return false;
    }
    const QJniObject resources = activity.callObjectMethod("getResources", "()Landroid/content/res/Resources;");
    if (!resources.isValid()) {
        clearException("getResources");
        return false;
    }
    const QJniObject config = resources.callObjectMethod("getConfiguration", "()Landroid/content/res/Configuration;");
    if (!config.isValid()) {
        clearException("getConfiguration");
        return false;
    }
    const jint uiMode = config.getField<jint>("uiMode");
    clearException("uiMode");
    dark = (uiMode & kUiModeNightMask) == kUiModeNightYes;
    return true;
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

    dark = true;
    readNightMode(dark);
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

bool questerPlatformScheme(const QColor &seed, bool dark, MaterialScheme &scheme)
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        return false;
    }

    if (sdkLevel() < kApiDynamicColors) {
        qDebug("quester: API %d has no android.R.color dynamic palette — deriving the scheme", sdkLevel());
        return false;
    }

    // The activity's resources carry the current configuration, so getColor()
    // returns the palette the system UI is using right now (wallpaper colors
    // included) rather than a static default.
    QSet<QString> resolved;
    scheme = materialSchemeFromAndroidSystemColors(seed, dark, [&](const char *tone) {
        const uint32_t argb = systemTone(activity, tone);
        if (argb)
            resolved.insert(QString::fromLatin1(tone));
        return argb;
    });

    if (resolved.isEmpty()) {
        qWarning("quester: no android.R.color dynamic tones — deriving the scheme from the wallpaper seed");
        return false;
    }
    if (resolved.size() < 15)
        qInfo("quester: partial system palette (%d/15 tones), rest derived from the seed",
              int(resolved.size()));

    // Android's tone numbering is the Material 3 tone times 10 (0 = black,
    // 1000 = white), and materialpalette.cpp flips the table if a device's
    // overlay numbers it the other way. One line of raw grays, logged once, says
    // which reading a given OEM image actually uses.
    static bool logged = false;
    if (!logged) {
        logged = true;
        const auto gray = [&](const char *tone) {
            const uint32_t argb = systemTone(activity, tone);
            return argb ? qGray(QColor::fromRgba(static_cast<QRgb>(argb)).rgb()) : -1;
        };
        qInfo("quester: system tone grays n1_0=%d n1_100=%d n1_500=%d n1_900=%d n1_1000=%d "
              "a1_100=%d a1_400=%d a1_800=%d a1_1000=%d (dark=%d)",
              gray("system_neutral1_0"), gray("system_neutral1_100"), gray("system_neutral1_500"),
              gray("system_neutral1_900"), gray("system_neutral1_1000"),
              gray("system_accent1_100"), gray("system_accent1_400"), gray("system_accent1_800"),
              gray("system_accent1_1000"), int(dark));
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
    if (sdkLevel() >= 30) {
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

bool questerPlatformAppearanceMayHaveChanged()
{
    // The change source here is an event, not a poll: every signal counts.
    return true;
}

bool questerPlatformColorSchemeDark(bool &dark)
{
    return readNightMode(dark);
}

bool questerPlatformAccentColor(QColor &accent)
{
    Q_UNUSED(accent)
    // Android's accent arrives with the whole Monet palette through
    // questerPlatformScheme(), so SystemTheme.highlightColor already is it.
    return false;
}

void questerApplySystemPalette(bool dark, const QColor &accent)
{
    Q_UNUSED(dark)
    Q_UNUSED(accent)
    // applyScheme() publishes the Material You palette as the application
    // palette; overwriting it with a desktop-style set would break Kirigami.
}

QuesterSchemeWatcher *questerPlatformSchemeWatcher()
{
    // Android delivers Configuration changes through Qt's own events, which
    // re-run SystemTheme::refresh() — no separate notification source needed.
    return nullptr;
}
