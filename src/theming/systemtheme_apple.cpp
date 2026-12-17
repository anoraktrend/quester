// PureDarwin / macOS system theme source: the desktop's appearance is a set of
// global-domain preferences, not an API. PureDarwin has no settings portal and
// its theme lives in AppKit, which a Qt/Wayland client does not link, so this
// reads the same keys AppKit reads, with CoreFoundation only:
//
//   mode    AppleInterfaceStyle == "Dark" (absent = light), unless
//           AppleInterfaceStyleSwitchesAutomatically is true, in which case
//           AppKit ignores the string and uses dark between 19:00 and 07:00
//           (src/Frameworks/AppKit/NSAppearance.m systemAppearanceName())
//   accent  AppleAccentColor integer index, overridden by the theme string
//           default PDThemeAccentColor ("r g b [a]", components 0..1)
//   colors  the theme plist's `colors` dict, falling back to AppKit's built-in
//           light/dark tables (src/Frameworks/AppKit/NSColor.subproj/NSColor.m)
//
// Live changes arrive as a notify(3) wakeup: Settings posts
// AppleInterfaceThemeChangedNotification on NSDistributedNotificationCenter,
// which PureDarwin's Foundation carries on the name
// "org.puredarwin.distributed_notification" (see the design doc, section 4a).
// CF's own distributed center uses a different wire prefix and is not what
// Settings posts on; and notify_register_dispatch() would need the dispatch
// main queue drained, which Qt's wayland QPA never does - hence the file
// descriptor registration plus a QSocketNotifier here.
//
// Compiled for APPLE only (see CMakeLists.txt).

#include "systemtheme_platform.h"
#include "systemtheme_watcher.h"

#include <QByteArray>
#include <QColor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPalette>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

#include <CoreFoundation/CoreFoundation.h>

#include <climits>
#include <cstdint>
#include <ctime>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#if __has_include(<notify.h>)
#include <notify.h>
#else
// PureDarwin ships no <notify.h> (only <mach/notify.h>, a different API), but its
// libsystem_notify.dylib does export these, so re-declare what we call.
//
// The state argument is uint64_t, not int, and that is a measured fact about a
// header we do not have: a canary probe on the guest prefilled 16 bytes with
// 0xAA, called notify_get_state, and eight of them came back changed.  Declaring
// int * compiles and seems to work while writing four bytes past the local, which
// is the bug this fallback carried until 1.7.1.  It agrees with Apple's own
// notify.h - "uint32_t notify_get_state(int token, uint64_t *state64)" - so the
// same type is right on both sides, and were an SDK to disagree we would get a
// compile error rather than stack corruption.
extern "C" {
uint32_t notify_register_file_descriptor(const char *name, int *notify_fd, int flags, int *out_token);
uint32_t notify_cancel(int token);
uint32_t notify_get_state(int token, uint64_t *state);
}
#endif

namespace
{

// The global-domain plist PD's CF reads for kCFPreferencesAnyApplication. The
// guest has no cfprefsd, so this file *is* the source of truth, and its mtime
// says whether anything could have changed (see below).
//
// Resolved through CF, not $HOME: CFCopyHomeDirectoryURLForUser prefers
// getpwuid()->pw_dir (CFPlatform.c:240), so with a temp HOME - our test recipe
// - $HOME would point at a file nobody reads.
QString globalDomainPath()
{
    // Same resolution PD's CF uses (CFPlatform.c:240): the passwd entry, which
    // ignores $HOME. Not CFCopyHomeDirectoryURLForUser - PD's SDK does not
    // declare it.
    struct passwd *pw = getpwuid(getuid());
    const QByteArray home = pw != nullptr ? QFile::encodeName(QString::fromUtf8(pw->pw_dir)) : QByteArray();
    if (home.isEmpty())
        return QString();
    return QString::fromUtf8(home) + QStringLiteral("/Library/Preferences/.GlobalPreferences.plist");
}

qint64 g_domainSize = -1;
time_t g_domainMTime = 0;
bool g_autoSwitches = false; // set by questerPlatformColorSchemeDark

CFPropertyListRef copyGlobalValue(const char *key)
{
    // AppKit synchronizes before every read: PD's CF caches the domain
    // in-process, so without this an out-of-process write stays invisible.
    // CF's own synchronize consults the file's attributes before parsing
    // (CFXMLPreferencesDomain.c:161), so an unchanged file costs little.
    CFPreferencesAppSynchronize(kCFPreferencesAnyApplication);
    CFStringRef cfKey = CFStringCreateWithCString(nullptr, key, kCFStringEncodingUTF8);
    CFPropertyListRef value = CFPreferencesCopyAppValue(cfKey, kCFPreferencesAnyApplication);
    CFRelease(cfKey);
    return value;
}

QColor colorFromComponents(double r, double g, double b, double a)
{
    return QColor::fromRgbF(qBound(0.0, r, 1.0), qBound(0.0, g, 1.0), qBound(0.0, b, 1.0), qBound(0.0, a, 1.0));
}

// "0.2 0.4 0.8" or "0 0 0 0.5", components 0..1 - the theme file's colour form.
bool parseThemeColorString(const QString &text, QColor &out)
{
    const QStringList parts = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() < 3)
        return false;
    bool ok = true;
    double v[4] = {0, 0, 0, 1};
    for (int i = 0; i < 4 && i < parts.size(); ++i)
        v[i] = parts.at(i).toDouble(&ok);
    if (!ok)
        return false;
    out = colorFromComponents(v[0], v[1], v[2], v[3]);
    return true;
}

// The theme in use: ~/Library/Themes/Default.theme/Info.plist, then
// /Library/Themes/..., then /System/Library/Themes/Default.plist. Returns the
// `colors` dictionary, or nullptr.
CFDictionaryRef copyThemeColors()
{
    static CFDictionaryRef cached = nullptr;
    static bool tried = false;
    if (tried)
        return cached;
    tried = true;

    const QStringList paths = {
        QDir::homePath() + QLatin1String("/Library/Themes/Default.theme/Info.plist"),
        QStringLiteral("/Library/Themes/Default.theme/Info.plist"),
        QStringLiteral("/System/Library/Themes/Default.plist"),
    };
    for (const QString &path : paths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        file.close();
        CFDataRef data = CFDataCreate(nullptr, (const UInt8 *)bytes.constData(), bytes.size());
        if (data == nullptr)
            continue;
        CFPropertyListRef top = CFPropertyListCreateWithData(nullptr, data, kCFPropertyListImmutable, nullptr, nullptr);
        CFRelease(data);
        if (top == nullptr)
            continue;
        if (CFGetTypeID(top) == CFDictionaryGetTypeID()) {
            CFDictionaryRef colors = (CFDictionaryRef)CFDictionaryGetValue((CFDictionaryRef)top, CFSTR("colors"));
            if (colors && CFGetTypeID(colors) == CFDictionaryGetTypeID()) {
                cached = (CFDictionaryRef)CFRetain(colors);
                CFRelease(top);
                return cached;
            }
        }
        CFRelease(top);
    }
    return nullptr;
}

// AppKit's built-in tables (NSColor.m _pdSystemColors / _pdSystemDarkColors),
// overridden by the theme file's `colors` dict when it names the same key.
QColor systemColor(const char *name, bool dark, double lr, double lg, double lb, double la, double dr, double dg,
                   double db, double da)
{
    CFDictionaryRef colors = copyThemeColors();
    if (colors) {
        CFStringRef key = CFStringCreateWithCString(nullptr, name, kCFStringEncodingUTF8);
        CFPropertyListRef value = CFDictionaryGetValue(colors, key);
        CFRelease(key);
        if (value) {
            CFPropertyListRef chosen = value;
            if (CFGetTypeID(value) == CFDictionaryGetTypeID()) {
                chosen = CFDictionaryGetValue((CFDictionaryRef)value, dark ? CFSTR("dark") : CFSTR("light"));
                if (chosen == nullptr)
                    chosen = CFDictionaryGetValue((CFDictionaryRef)value, CFSTR("light"));
            }
            if (chosen && CFGetTypeID(chosen) == CFStringGetTypeID()) {
                char buf[128] = {0};
                if (CFStringGetCString((CFStringRef)chosen, buf, sizeof(buf), kCFStringEncodingUTF8)) {
                    QColor parsed;
                    if (parseThemeColorString(QString::fromUtf8(buf), parsed))
                        return parsed;
                }
            }
        }
    }
    return dark ? colorFromComponents(dr, dg, db, da) : colorFromComponents(lr, lg, lb, la);
}

bool themeAccentString(QColor &out)
{
    CFPropertyListRef value = copyGlobalValue("PDThemeAccentColor");
    if (value == nullptr)
        return false;
    bool ok = false;
    if (CFGetTypeID(value) == CFStringGetTypeID()) {
        char buf[128] = {0};
        if (CFStringGetCString((CFStringRef)value, buf, sizeof(buf), kCFStringEncodingUTF8))
            ok = parseThemeColorString(QString::fromUtf8(buf), out);
    }
    CFRelease(value);
    return ok;
}

} // namespace
// Exported (not in the anonymous namespace): SystemTheme::refreshScheme() calls
// this before doing any CF work. One stat() decides whether the in-process
// domain cache has to be re-synchronized and re-read.
//
// When the desktop switches by the clock instead of by key
// (AppleInterfaceStyleSwitchesAutomatically) there is no file change to watch, so
// every tick counts as a change.
bool questerPlatformAppearanceMayHaveChanged()
{
    if (g_autoSwitches)
        return true;
    const QString path = globalDomainPath();
    struct stat st {};
    if (path.isEmpty() || ::stat(path.toLocal8Bit().constData(), &st) != 0)
        return true; // cannot tell: read
    if (st.st_mtime == g_domainMTime && st.st_size == g_domainSize)
        return false;
    g_domainMTime = st.st_mtime;
    g_domainSize = st.st_size;
    return true;
}


bool questerPlatformTheme(QColor &, bool &)
{
    // No wallpaper-derived dynamic colors off Android.
    return false;
}

bool questerPlatformScheme(const QColor &, bool, MaterialScheme &)
{
    return false;
}

void questerApplySystemBars(const QColor &, bool)
{
    // No OS system bars to tint on desktop.
}

bool questerPlatformColorSchemeDark(bool &dark)
{
    // Auto first: AppKit then follows the clock, dark from 19:00 to 07:00.
    CFPropertyListRef automatic = copyGlobalValue("AppleInterfaceStyleSwitchesAutomatically");
    g_autoSwitches = automatic && CFGetTypeID(automatic) == CFBooleanGetTypeID()
                     && CFBooleanGetValue((CFBooleanRef)automatic);
    if (g_autoSwitches) {
        CFRelease(automatic);
        std::time_t now = std::time(nullptr);
        std::tm local {};
        localtime_r(&now, &local);
        dark = local.tm_hour >= 19 || local.tm_hour < 7;
        return true;
    }
    if (automatic)
        CFRelease(automatic);

    CFPropertyListRef style = copyGlobalValue("AppleInterfaceStyle");
    bool isDark = false;
    if (style && CFGetTypeID(style) == CFStringGetTypeID())
        isDark = CFStringCompare((CFStringRef)style, CFSTR("Dark"), kCFCompareCaseInsensitive) == kCFCompareEqualTo;
    if (style)
        CFRelease(style);
    // The key being absent is itself the answer: light.
    dark = isDark;
    return true;
}

bool questerPlatformAccentColor(QColor &accent)
{
    if (themeAccentString(accent))
        return true;

    // +[NSColor controlAccentColor]'s table; unset means blue.
    static const struct
    {
        int value;
        int r, g, b;
    } accents[] = {
        {-1, 0x8c, 0x8c, 0x8c}, {0, 0xe5, 0x48, 0x3f}, {1, 0xf0, 0x8a, 0x24}, {2, 0xf2, 0xc2, 0x30},
        {3, 0x4c, 0xae, 0x4f},  {4, 0x00, 0x7a, 0xff}, {5, 0x9b, 0x4f, 0xd1}, {6, 0xe0, 0x45, 0x7b},
    };
    int value = 4;
    CFPropertyListRef pref = copyGlobalValue("AppleAccentColor");
    if (pref) {
        if (CFGetTypeID(pref) == CFNumberGetTypeID()) {
            int read = 4;
            CFNumberGetValue((CFNumberRef)pref, kCFNumberIntType, &read);
            value = read;
        }
        CFRelease(pref);
    }
    for (const auto &entry : accents) {
        if (entry.value == value) {
            accent = QColor(entry.r, entry.g, entry.b);
            return true;
        }
    }
    accent = QColor(0x00, 0x7a, 0xff);
    return true;
}

void questerApplySystemPalette(bool dark, const QColor &accent)
{
    const QColor window = systemColor("windowBackgroundColor", dark, 0.93, 0.93, 0.93, 1.0, 0.20, 0.20, 0.20, 1.0);
    const QColor base = systemColor("controlBackgroundColor", dark, 1.0, 1.0, 1.0, 1.0, 0.12, 0.12, 0.12, 1.0);
    const QColor alternate =
        systemColor("controlAlternatingRowColor", dark, 0.96, 0.96, 0.96, 1.0, 0.16, 0.16, 0.16, 1.0);
    const QColor button = systemColor("controlColor", dark, 0.85, 0.85, 0.85, 1.0, 0.25, 0.25, 0.25, 1.0);
    const QColor buttonText = systemColor("controlTextColor", dark, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0, 0.85);
    const QColor text = systemColor("textColor", dark, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0, 1.0);
    const QColor label = systemColor("labelColor", dark, 0.0, 0.0, 0.0, 0.85, 1.0, 1.0, 1.0, 0.85);
    const QColor placeholder = systemColor("placeholderTextColor", dark, 0.0, 0.0, 0.0, 0.25, 1.0, 1.0, 1.0, 0.25);
    const QColor link = systemColor("linkColor", dark, 0.0, 0.41, 0.85, 1.0, 0.25, 0.61, 1.0, 1.0);

    QPalette pal;
    pal.setColor(QPalette::Window, window);
    pal.setColor(QPalette::WindowText, label);
    pal.setColor(QPalette::Base, base);
    pal.setColor(QPalette::AlternateBase, alternate);
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::Button, button);
    pal.setColor(QPalette::ButtonText, buttonText);
    pal.setColor(QPalette::Highlight, accent.isValid() ? accent : QColor(0x00, 0x63, 0xe0));
    pal.setColor(QPalette::HighlightedText, QColor(0xff, 0xff, 0xff));
    pal.setColor(QPalette::Link, link);
    pal.setColor(QPalette::PlaceholderText, placeholder);
    pal.setColor(QPalette::ToolTipBase, window);
    pal.setColor(QPalette::ToolTipText, text);
    if (auto *app = qApp)
        app->setPalette(pal);
}

namespace
{

// Wakes on Settings' appearance post. CF's distributed center is deliberately
// not used: it listens on a different notify name than Foundation posts.
class PdSchemeWatcher : public QuesterSchemeWatcher
{
public:
    PdSchemeWatcher()
    {
        int fd = -1;
        int token = -1;
        const uint32_t status =
            notify_register_file_descriptor("org.puredarwin.distributed_notification", &fd, 0, &token);
        if (status != 0 || fd < 0) {
            qWarning("quester: notify_register_file_descriptor failed (0x%x) - appearance changes need a restart",
                     status);
            return;
        }
        m_token = token;
        // Qt requires the descriptor to be non-blocking, and notify(3)'s fd stays
        // readable until the state is fetched: a blocking drain loop here hangs the
        // whole event loop after the first post (measured on the guest - the app
        // stopped ticking and never saw another change). One non-blocking read, then
        // acknowledge with notify_get_state(), is what delivers the next one.
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags >= 0)
            ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this, fd]() {
            uint64_t dummy = 0;
            ::read(fd, &dummy, sizeof(dummy)); // never loop: the fd can stay readable
            // The acknowledgement named in the comment above.  Its state argument is
            // uint64_t on both sides: Apple's notify.h declares it so, and a canary
            // probe showed PureDarwin's libnotify writes eight bytes through the
            // pointer even though it ships no header to say so.
            uint64_t state = 0;
            notify_get_state(m_token, &state);
            emit mightHaveChanged();
        });

        // Safety net, not the main path: the fd above delivers Settings' post
        // instantly. A change that never posts - a preference edited by hand, or a
        // theme file swapped - still gets picked up here, one stat() per second,
        // with the full CF read only when that file's mtime or size moved.
        auto *pollTimer = new QTimer(this);
        connect(pollTimer, &QTimer::timeout, this, [this]() { emit mightHaveChanged(); });
        pollTimer->start(1000);
    }

    ~PdSchemeWatcher() override
    {
        if (m_token >= 0)
            notify_cancel(m_token);
    }

private:
    int m_token = -1;
    QSocketNotifier *m_notifier = nullptr;
};

} // namespace

QuesterSchemeWatcher *questerPlatformSchemeWatcher()
{
    return new PdSchemeWatcher();
}
