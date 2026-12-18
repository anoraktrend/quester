#include "audiovisualizer.h"
#if !defined(__APPLE__) && !defined(__ANDROID__)
#include "dbus.h"
#endif

// New library/backend headers
#include "library/librarydatabase.h"
#include "library/trackmetadata.h"
#include "library/medialibraryscanner.h"
#include "library/coverartprovider.h"
#include "library/musicbrainzlookup.h"
#include "library/jellyfinclient.h"
#include "statistics.h"
#include "player/mediaplayermanager.h"
#include "player/queuemanager.h"
#include "player/playlistmanager.h"
#include "player/audiooutputselector.h"
#include "models/qtrackmodel.h"
#include "models/qalbummodel.h"
#include "models/qartistmodel.h"
#include "models/qqueuemodel.h"
#include "models/qplaylistmodel.h"
#include <QFileInfo>
#include <QtGui/qtgui-config.h>
#include <QApplication>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QIcon>
#include <QImageWriter>
#include <QQmlApplicationEngine>
#include <array>
#include <memory>
#include <string_view>
#include <iostream>
#include <QLocale>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include "settingswrapper.h"
#include "theming/icontint.h"
#include "theming/systemtheme.h"
#include "theming/systemtheme_platform.h"
#include "platform/androidwindow.h"
#if !defined(__APPLE__) && !defined(__ANDROID__)
#include "trayicon.h"
#endif
#include <QtQml>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QStandardPaths>
#include <QLibraryInfo>
#include <QUrl>
#include <QtGlobal>
#if !defined(__APPLE__) && !defined(__ANDROID__)
#include <QDBusMetaType>
#endif
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <QLocalServer>
#include <QTimer>
#include <QLocalSocket>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QMutex>
#include <csignal>
#include <cstdint>
#include <functional>
#ifdef Q_OS_ANDROID
#include <android/log.h>
#endif
#if defined(QUESTER_USE_LIBUNWIND)
#define UNW_LOCAL_ONLY
#include <libunwind.h>
#endif
#if __has_include(<execinfo.h>) && !defined(Q_OS_ANDROID)
// bionic exposes execinfo.h only from API 33 — the Qt Android toolchain
// targets API 28, so the declarations are absent
#include <execinfo.h>
#define QUESTER_HAS_EXECINFO 1
#endif

using namespace Qt::StringLiterals;

constexpr int DEFAULT_ICON_SIZE = 32;
constexpr int BLUR_THUMB_SIZE = 64;

#if defined(QUESTER_USE_LIBUNWIND) || defined(QUESTER_HAS_EXECINFO)
const int BACKTRACE_SIZE = 64;
#endif
const int MAX_LOG_FILES = 5;
const int SOCKET_TIMEOUT_MS = 500;
const int WRITE_TIMEOUT_MS = 1000;

class ThemeImageProvider : public QQuickImageProvider
{
public:
    ThemeImageProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    auto requestPixmap(const QString &id, QSize * /*size*/, const QSize &requestedSize) -> QPixmap override
    {
        int width = requestedSize.width() > 0 ? requestedSize.width() : DEFAULT_ICON_SIZE;
        int height = requestedSize.height() > 0 ? requestedSize.height() : DEFAULT_ICON_SIZE;

        return QIcon::fromTheme(id).pixmap(width, height);
    }
};

class BlurImageProvider : public QQuickImageProvider
{
public:
    BlurImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    auto requestImage(const QString &id, QSize * /*size*/, const QSize & /*requestedSize*/) -> QImage override
    {
        QImage img;
        if (id.startsWith(QStringLiteral("data:"))) {
            QString base64 = id.mid(id.indexOf(u',') + 1);
            // Use UTF-8 for proper handling of international characters in base64 data
            img.loadFromData(QByteArray::fromBase64(base64.toUtf8()));
        } else {
            QUrl url(id);
            img.load(url.isLocalFile() ? url.toLocalFile() : id);
        }

        if (img.isNull()) return {};

        // Fast Blur: Fast path using downscaling
        // Scaling down averages pixels (box blur), scaling up interpolates (smooths).
        if (img.width() > BLUR_THUMB_SIZE) {
            img = img.scaledToWidth(BLUR_THUMB_SIZE, Qt::SmoothTransformation);
        }

        return img;
    }
};

static std::unique_ptr<QFile> g_logFile; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static QMutex g_logMutex; // NOLINT
static bool g_isDetached = false; // NOLINT

#if defined(QUESTER_USE_LIBUNWIND) && !defined(QUESTER_HAS_EXECINFO)
static void writeStackAddress(int fd, const void* address)
{
    constexpr char digits[] = "0123456789abcdef";
    std::uintptr_t value = reinterpret_cast<std::uintptr_t>(address);
    std::array<char, sizeof(value) * 2 + 4> line{};
    line[0] = ' ';
    line[1] = '0';
    line[2] = 'x';
    for (std::size_t digit = 0; digit < sizeof(value) * 2; ++digit) {
        const auto shift = static_cast<unsigned>((sizeof(value) * 2 - digit - 1) * 4);
        line[digit + 3] = digits[(value >> shift) & 0xf];
    }
    line.back() = '\n';
    if (write(fd, line.data(), line.size()) == -1) {}
}
#endif

void crashHandler(int sig)
{
    // KISS: A minimal crash handler using standard POSIX calls.
    // It avoids allocating memory (which is unsafe in signal handlers) and writes directly to the file descriptor.
    if (g_logFile) {
        int fd = g_logFile->handle();
        if (fd != -1) {
            std::string_view msg = "\nFATAL: Application crashed.\n";
#if defined(QUESTER_USE_LIBUNWIND) || defined(QUESTER_HAS_EXECINFO)
            msg = "\nFATAL: Application crashed. Stack trace:\n";
#endif
            if (write(fd, msg.data(), msg.size()) == -1) {}
#if defined(QUESTER_USE_LIBUNWIND) || defined(QUESTER_HAS_EXECINFO)
            std::array<void*, BACKTRACE_SIZE> array = {};
#if defined(QUESTER_USE_LIBUNWIND)
            int size = unw_backtrace(array.data(), BACKTRACE_SIZE);
#else
            int size = backtrace(array.data(), BACKTRACE_SIZE);
#endif
#if defined(QUESTER_HAS_EXECINFO)
            backtrace_symbols_fd(array.data(), size, fd);
#elif defined(QUESTER_USE_LIBUNWIND)
            for (int frame = 0; frame < size; ++frame) {
                writeStackAddress(fd, array[frame]);
            }
#endif
#endif
            fsync(fd);
        }
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

void myMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    Q_UNUSED(context);
    QMutexLocker locker(&g_logMutex);
    
    QString txt;
    switch (type) {
    case QtDebugMsg:    txt = QStringLiteral("DEBUG: %1").arg(msg); break;
    case QtInfoMsg:     txt = QStringLiteral("INFO: %1").arg(msg); break;
    case QtWarningMsg:  txt = QStringLiteral("WARNING: %1").arg(msg); break;
    case QtCriticalMsg: txt = QStringLiteral("CRITICAL: %1").arg(msg); break;
    case QtFatalMsg:    txt = QStringLiteral("FATAL: %1").arg(msg); break;
    }

#ifdef Q_OS_ANDROID
    // No writable app logs are reachable without run-as on a release build —
    // mirror every Qt message to logcat (tag: quester).
    const android_LogPriority prio = type == QtDebugMsg   ? ANDROID_LOG_DEBUG
                                     : type == QtInfoMsg     ? ANDROID_LOG_INFO
                                     : type == QtWarningMsg  ? ANDROID_LOG_WARN
                                     : type == QtCriticalMsg ? ANDROID_LOG_ERROR
                                                             : ANDROID_LOG_FATAL;
    __android_log_print(prio, "quester", "%s", qPrintable(txt));
#endif
    if (g_logFile && g_logFile->isOpen()) {
        QTextStream out(g_logFile.get());
        out << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz ")) << txt << Qt::endl;
    }
    
    // Also write to stderr for console output
    if (!g_isDetached) {
        QByteArray data = txt.toLocal8Bit();
        write(2, data.constData(), data.size());
        write(2, "\n", 1);
    }
}

#ifdef __APPLE__
// PureDarwin is a Darwin *kernel* with neither Apple's frameworks (no
// AVFoundation media backend, no Cocoa/WindowServer) nor its Drivers: the
// desktop is a Wayland session (neuswc) started by a launchd job that a
// Dock/Finder launch does not inherit, so a bundle started that way gets HOME,
// USER and PATH only.  Everything pdqt/run-quester.sh exports is therefore
// re-derived here - in the same order, and only where the caller left the
// variable empty - so the bundle is self-contained.  PureDarwin reports
// ProductName "PureDarwin" in SystemVersion.plist; Apple's builds never do.
bool runningOnPureDarwin()
{
    static const bool detected = [] {
        QFile file(QStringLiteral("/System/Library/CoreServices/SystemVersion.plist"));
        return file.open(QIODevice::ReadOnly)
            && file.readAll().contains("PureDarwin");
    }();
    return detected;
}

void setEnvIfUnset(const char *name, const QByteArray &value)
{
    if (qEnvironmentVariableIsEmpty(name))
        qputenv(name, value);
}

// Qt Quick's shader effects (MultiEffect: the visualizer's blurred artwork, the
// dialog's dim blur) need an accelerated scene graph.  PureDarwin has no OpenGL,
// but it does ship a Vulkan loader with the venus driver, which draws on the host
// GPU through virtio-gpu, and a lavapipe software driver behind the same loader.
// Whichever Qt was configured without, asking for it is fatal - Qt prints
// "Failed to initialize graphics backend" and exits instead of falling back - so
// the choice is made from what this build actually has.
bool vulkanSceneGraphAvailable()
{
#if QT_CONFIG(vulkan)
    return QFileInfo::exists(QStringLiteral("/usr/lib/libvulkan.1.dylib"))
        || QFileInfo::exists(QStringLiteral("/usr/lib/libvulkan.dylib"));
#else
    return false;
#endif
}

void applyPureDarwinEnvironment()
{
    // Find the compositor without listing directories: /var/run/user/<other uid>
    // is mode 0700/0711, so a client that is not that user cannot read it, while
    // stat() through it works.  libwayland names its first socket wayland-0.
    static const char *kSocketNames[] = {"wayland-0", "wayland-1", "wayland-2"};
    QStringList candidates;
    const QByteArray current = qgetenv("XDG_RUNTIME_DIR");
    if (!current.isEmpty())
        candidates << QString::fromLocal8Bit(current);
    candidates << QStringLiteral("/var/run/user/%1").arg(getuid())
               << QStringLiteral("/var/run/user/0");

    QString socket;
    for (const QString &dir : candidates) {
        for (const char *name : kSocketNames) {
            const QString path = dir + QLatin1Char('/') + QString::fromLatin1(name);
            if (QFileInfo::exists(path)) {
                socket = path;
                break;
            }
        }
        if (!socket.isEmpty())
            break;
    }

    if (socket.isEmpty()) {
        // No compositor: leave the display variables alone and let Qt report
        // which platform plugin it fell back to.
        qWarning("quester: no Wayland socket found - PureDarwin's compositor is not "
                 "running, or it is not reachable from this account");
    } else {
        setEnvIfUnset("WAYLAND_DISPLAY", socket.toUtf8());
        // Keep the caller's runtime dir: the socket may live in the compositor
        // owner's directory, which this process must not use for its own files.
        if (qEnvironmentVariableIsEmpty("XDG_RUNTIME_DIR")) {
            const QString own = QStringLiteral("/var/run/user/%1").arg(getuid());
            QDir dir(own);
            if (dir.exists() || dir.mkpath(QStringLiteral(".")))
                setEnvIfUnset("XDG_RUNTIME_DIR", own.toUtf8());
            else
                setEnvIfUnset("XDG_RUNTIME_DIR", QFileInfo(socket).absolutePath().toUtf8());
        }
    }

    setEnvIfUnset("QT_QPA_PLATFORM", "wayland");
    if (vulkanSceneGraphAvailable()) {
        // Shader effects work, and the scene graph runs on the host GPU.
        setEnvIfUnset("QSG_RHI_BACKEND", "vulkan");
    } else {
        // This Qt was built without Vulkan (or the machine has no loader): the
        // software raster is the only backend left, and shader effects are skipped.
        setEnvIfUnset("QT_QUICK_BACKEND", "software");
    }
    // PD's libxkbcommon was packaged with a dead /nix/store keymap root.
    if (QFileInfo::exists(QStringLiteral("/usr/share/X11/xkb")))
        setEnvIfUnset("XKB_CONFIG_ROOT", "/usr/share/X11/xkb");
    // There is no AVFoundation backend on PD; the ffmpeg plugin is the only one
    // shipped in the bundle.
    setEnvIfUnset("QT_MEDIA_BACKEND", "ffmpeg");
    // No Qt Quick Controls platform theme, so QML draws its own fallback
    // palette (noPlatformTheme) and Material.theme comes from that; the
    // light/dark choice follows the desktop through SystemTheme.
    setEnvIfUnset("QUESTER_NO_PLATFORM_THEME", "1");
    setEnvIfUnset("QT_QUICK_CONTROLS_STYLE", "Material");

    // Mirror the desktop appearance into the Material style *defaults*. Kirigami's
    // platform theme builds its header/drawer colors from those rather than from
    // the attached Material properties (measured: per-item Material props leave
    // Kirigami-internal colors on the stock palette), and the style reads this
    // environment once, when the first control is created. QML's Material.theme
    // binding on the window carries any later change to Quester's own items.
    bool dark = true;
    if (questerPlatformColorSchemeDark(dark))
        setEnvIfUnset("QT_QUICK_CONTROLS_MATERIAL_THEME", dark ? "Dark" : "Light");
    QColor accent;
    if (questerPlatformAccentColor(accent) && accent.isValid())
        setEnvIfUnset("QT_QUICK_CONTROLS_MATERIAL_ACCENT", accent.name(QColor::HexRgb).toUtf8());
}
#endif

auto main(int argc, char *argv[]) -> int
{
    // Command-line argument parsing
    bool shouldDetach = true;
    bool showHelp = false;
    bool startMinimized = false;
    bool startFullscreen = false;
    QString audioSource;
    QString startView = "library";  // Possible values: library, visualizer, queue, playlists, wrapped, settings
    QString startViewMode = "artists"; // Possible values: tracks, grid, artists

    int newArgc = 0;
    for (int i = 0; i < argc; ++i) { // NOLINT
        const char *arg = argv[i]; // NOLINT
        
        if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
            showHelp = true;
        } else if (std::strcmp(arg, "--no-detach") == 0) {
            shouldDetach = false;
        } else if (std::strcmp(arg, "--visualizer") == 0 || std::strcmp(arg, "-v") == 0) {
            startView = "visualizer";
        } else if (std::strcmp(arg, "--minimized") == 0 || std::strcmp(arg, "-m") == 0) {
            startMinimized = true;
        } else if (std::strcmp(arg, "--fullscreen") == 0 || std::strcmp(arg, "-f") == 0) {
            startFullscreen = true;
        } else if (std::strcmp(arg, "--audio-source") == 0 && (i + 1 < argc)) {
            audioSource = QString::fromUtf8(argv[++i]); // NOLINT
        } else if (std::strcmp(arg, "--view") == 0 && (i + 1 < argc)) {
            startView = QString::fromUtf8(argv[++i]).toLower(); // NOLINT
        } else if (std::strcmp(arg, "--view-mode") == 0 && (i + 1 < argc)) {
            startViewMode = QString::fromUtf8(argv[++i]).toLower(); // NOLINT
        } else {
            argv[newArgc++] = argv[i]; // NOLINT
        }
    }
    argc = newArgc;
    argv[argc] = nullptr; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)

    // Show help
    if (showHelp) {
        std::cout << "Quester - Music Player with Visualization\n\n";
        std::cout << "Usage: quester [OPTIONS]\n\n";
        std::cout << "Options:\n";
        std::cout << "  --help, -h                Show this help message\n";
        std::cout << "  --no-detach               Run in foreground (do not detach from terminal)\n";
        std::cout << "  --visualizer, -v          Start directly in visualizer mode\n";
        std::cout << "  --view <view>             Start in specific view (library, visualizer, queue, playlists, wrapped)\n";
        std::cout << "  --view-mode <mode>        Start with specific library mode (tracks, grid, artists)\n";
        std::cout << "  --minimized, -m           Start minimized to system tray\n";
        std::cout << "  --fullscreen, -f          Start in fullscreen mode\n";
#ifdef __APPLE__
        std::cout << "  --audio-source <source>   Set visualiser audio source (decoder [default], "
                     "coreaudio [microphone], fifo)\n";
#else
        std::cout << "  --audio-source <source>   Set audio input source (pulseaudio, pipewire, fifo)\n";
#endif
        std::cout << "\n";
        std::cout << "Examples:\n";
        std::cout << "  quester                   Start normally in library flow view\n";
        std::cout << "  quester --no-detach       Run in terminal\n";
        std::cout << "  quester --visualizer      Start in visualizer mode\n";
        std::cout << "  quester --view queue      Start in queue view\n";
        std::cout << "  quester --view library --view-mode grid  Start in library grid view\n";
        std::cout << "  quester --preset-path ~/my-presets --audio-source pipewire\n";
        return 0;
    }

#ifdef Q_OS_ANDROID
    // Never daemonize on Android: the Qt main loop runs on a JVM-created thread
    // and fork() gives the child no ART/JNI state, so the first JNI call in the
    // child aborts the process ("java_class == null"). Android also kills
    // detached processes that own no Activity.
    shouldDetach = false;
#endif
    if (shouldDetach) {
        pid_t pid = fork();
        if (pid < 0) return 1;
        if (pid > 0) return 0; // Parent exits

        setsid(); // Create new session

        // Second fork to prevent acquiring controlling terminal
        pid = fork();
        if (pid < 0) return 1;
        if (pid > 0) return 0; // First child exits

        // Redirect standard streams to /dev/null
        int devNull = open("/dev/null", O_RDWR); // NOLINT(cppcoreguidelines-pro-type-vararg)
        if (devNull != -1) {
            dup2(devNull, STDIN_FILENO);
            dup2(devNull, STDOUT_FILENO);
            dup2(devNull, STDERR_FILENO);
            if (devNull > 2) close(devNull);
        }
    }

    g_isDetached = shouldDetach;

#ifdef __APPLE__
    if (runningOnPureDarwin()) {
        applyPureDarwinEnvironment();
    } else if (qEnvironmentVariableIsEmpty("QT_MEDIA_BACKEND")) {
        // Craft's FFmpeg multimedia plugin is linked against a nonexistent
        // system libvpx and cannot load; use the native AVFoundation backend.
        qputenv("QT_MEDIA_BACKEND", "darwin");
    }
#endif
#ifdef Q_OS_ANDROID
    // Breeze icons + the Material Symbols font ship inside the APK; make the
    // assets/ prefix visible to QIcon/QStandardPaths before QApplication.
    qputenv("XDG_DATA_DIRS", QByteArray("assets:/") + qgetenv("XDG_DATA_DIRS"));
#endif
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Quester"));
    app.setOrganizationDomain(QStringLiteral("helltop.net"));
    app.setApplicationName(QStringLiteral("Quester"));
#ifndef Q_OS_ANDROID
    // Pin the desktop-entry identity to the file we install
    // (share/applications/quester.desktop).  Left alone, Qt builds the Wayland
    // app_id from organizationDomain + applicationName instead: measured with
    // WAYLAND_DEBUG=1 against a nested compositor it sent
    // xdg_toplevel.set_app_id("net.helltop.quester"), and a compositor matches
    // an app_id against <app_id>.desktop, so it found no entry at all and had to
    // guess the window's icon/launch action from heuristics.
    app.setDesktopFileName(QStringLiteral("quester"));
#endif

    // Icon theme.  Every platform has to end up with the same glyphs, and only a
    // KDE desktop ships a theme that answers the freedesktop names the chrome asks
    // for.  The build therefore bundles a curated set of Breeze *symbolic* drawings
    // (resources/icons/quester-symbolic, generated by tools/make-symbolic-theme.py
    // from the pinned vendor/breeze-icons submodule): single-colour currentColor art,
    // which is what the style's icon tint needs, because Breeze's normal action icons
    // are duotone and flatten into solid discs when tinted (measured for Oxygen the
    // same way).  Precedence: a desktop theme that already answers the names keeps
    // priority and the bundled theme is the fallback; where no theme is configured
    // (PureDarwin, the offscreen/CI path) or the configured one cannot answer a name
    // the UI needs, the bundled theme becomes the primary.  Qt only consults
    // fallbackThemeName when the primary theme has a name at all - measured with a
    // probe: themeName "" plus a valid fallback resolves nothing - so the empty case
    // must set a theme name, not just a fallback.
    //
    // Qt on Apple platforms hands QIconLoader only ":/icons" as theme search path:
    // QStandardPaths::GenericDataLocation there ignores XDG_DATA_HOME and
    // XDG_DATA_DIRS completely, so a theme installed in any of the usual data dirs
    // stays invisible and every QIcon::fromTheme() lookup comes back empty - the UI
    // then looks as if the icon theme were missing even though the theme itself loads
    // fine (verified with a probe that resolves media-playback-start once the path is
    // added by hand).  Add the standard locations explicitly; harmless elsewhere
    // because the list is only extended.
    {
        QStringList paths = QIcon::themeSearchPaths();
        const QList<QStandardPaths::StandardLocation> locations = {
            QStandardPaths::GenericDataLocation, QStandardPaths::AppDataLocation};
        for (const QStandardPaths::StandardLocation loc : locations) {
            for (const QString &base : QStandardPaths::standardLocations(loc)) {
                const QString icons = base + QLatin1String("/icons");
                if (!paths.contains(icons)) {
                    paths << icons;
                }
            }
        }
        for (const QString &icons : {QDir::homePath() + QLatin1String("/.local/share/icons"),
                                     QStringLiteral("/usr/local/share/icons"),
                                     QStringLiteral("/usr/share/icons")}) {
            if (!paths.contains(icons)) {
                paths << icons;
            }
        }
        // The bundled theme travels with the application: Contents/Resources/icons
        // inside a .app, share/icons under an install prefix, or the source tree of a
        // build tree (named at configure time).  Appended, so a system-installed
        // theme keeps priority.
        const QString appDir = QCoreApplication::applicationDirPath();
        QStringList bundled{appDir + QLatin1String("/../Resources/icons"),
                            appDir + QLatin1String("/../share/icons"),
                            appDir};
#ifdef QUESTER_BUNDLED_ICON_DIR
        // Build-tree location, so a development run finds the theme without install.
        bundled << QStringLiteral(QUESTER_BUNDLED_ICON_DIR);
#endif
#ifdef Q_OS_ANDROID
        // The APK's copy lives in assets.  QIconLoader walks real directories - a
        // theme packed into the .qrc is not found (measured with a probe) and every
        // relative search path is rewritten against QDir::currentPath() - so stage
        // the theme into the app data dir once, on first start, and use that.
        {
            const QString theme = QStringLiteral(QUESTER_ICON_THEME);
            const QString staged =
                QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                + QLatin1String("/icons");
            const QString src = QStringLiteral("assets:/icons/") + theme;
            if (QFileInfo::exists(src + QLatin1String("/index.theme"))
                && !QFileInfo::exists(staged + QLatin1Char('/') + theme
                                      + QLatin1String("/index.theme"))) {
                int copied = 0;
                for (QDirIterator it(src, QDir::Files, QDirIterator::Subdirectories);
                     it.hasNext();) {
                    const QString from = it.next();
                    const QString to = staged + QLatin1Char('/') + theme
                        + from.mid(src.size());
                    QDir().mkpath(QFileInfo(to).path());
                    if (QFile::copy(from, to)) {
                        ++copied;
                    }
                }
                qInfo("quester: staged %d bundled icon files into %s", copied, qPrintable(staged));
            }
            if (QFileInfo::exists(staged)) {
                bundled << staged;
            }
        }
#endif
        for (const QString &base : bundled) {
            if (!paths.contains(base) && QFileInfo::exists(base)) {
                paths << base;
            }
        }
        // A theme can also travel *inside* a self-contained bundle instead of being
        // staged out to a user directory: macdeployqt-style images keep it at
        // Contents/Resources/icons, and a flat bundle keeps it next to the binary.
        // Appended, so a system-installed theme still wins.
        for (const QString &base : {QCoreApplication::applicationDirPath()
                                        + QLatin1String("/../Resources/icons"),
                                    QCoreApplication::applicationDirPath()}) {
            if (!paths.contains(base) && QFileInfo::exists(base)) {
                paths << base;
            }
        }
        QIcon::setThemeSearchPaths(paths);
    }
    QIcon::setFallbackThemeName(QStringLiteral(QUESTER_ICON_THEME));
    // Escape hatch for users and for the tests: an explicit theme name wins over
    // both the desktop theme and the bundled one.
    const QByteArray forcedTheme = qgetenv("QUESTER_FORCE_ICON_THEME");
    if (!forcedTheme.isEmpty()) {
        QIcon::setThemeName(QString::fromLocal8Bit(forcedTheme));
    } else if (QIcon::themeName().isEmpty()
               || !QIcon::hasThemeIcon(QStringLiteral("media-playback-start"))) {
        QIcon::setThemeName(QStringLiteral(QUESTER_ICON_THEME));
    }
    // One line per start: on a platform where the chrome comes up without icons this
    // says whether the theme was found at all, which is otherwise only visible in a
    // screenshot (the PureDarwin and Android cases have no system theme to blame).
    qInfo("quester: icon theme '%s', fallback '%s', media-playback-start=%d, search paths: %s",
          qPrintable(QIcon::themeName()), qPrintable(QIcon::fallbackThemeName()),
          QIcon::hasThemeIcon(QStringLiteral("media-playback-start")),
          qPrintable(QIcon::themeSearchPaths().join(QLatin1Char(' '))));

    // Setup Logging
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir dir(cacheDir);
    if (!dir.exists()) dir.mkpath(QStringLiteral("."));
    
    QString logPath = cacheDir + "/quest.log";

    // 1. Detect unrenamed file (crash/unclean exit)
    if (QFile::exists(logPath)) {
        QFileInfo info(logPath);
        QString dateStr = info.lastModified().toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
        QString crashName = dir.filePath(QStringLiteral("quest-%1-crash.log").arg(dateStr));
        QFile::rename(logPath, crashName);
    }

    // KISS: Simple file-based log rotation. No need for a complex logging framework
    // when we just want to keep the last few runs for debugging.
    // 2. Rotate logs (Keep last 5)
    dir.setNameFilters(QStringList() << "quest-*.log");
    dir.setSorting(QDir::Time); // Newest first
    QFileInfoList logs = dir.entryInfoList();
    while (logs.size() >= MAX_LOG_FILES) {
        QFile::remove(logs.last().absoluteFilePath());
        logs.removeLast();
    }

    g_logFile = std::make_unique<QFile>(logPath);
    const bool logFileOpen = g_logFile->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
#ifdef Q_OS_ANDROID
    // A missing log file must never cost us diagnostics on Android: the logcat
    // bridge inside myMessageHandler is the only way to see Qt output on a
    // release-signed APK, so report the failure and install the handler anyway.
    __android_log_print(ANDROID_LOG_INFO, "quester", "log file %s: %s",
                        qPrintable(logPath), logFileOpen ? "opened" : qPrintable(g_logFile->errorString()));
#endif
    if (logFileOpen) {
        // Redirect stdout/stderr to log file if detached to capture library output
        if (g_isDetached) {
            int fd = g_logFile->handle();
            if (fd != -1) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
            }
        }
    } else {
        g_logFile.reset();
    }
    qInstallMessageHandler(myMessageHandler);

    // Install Signal Handlers
    signal(SIGSEGV, crashHandler);
    signal(SIGABRT, crashHandler);
    signal(SIGFPE, crashHandler);
    signal(SIGILL, crashHandler);
    signal(SIGBUS, crashHandler);

    QObject::connect(&app, &QCoreApplication::aboutToQuit, []() -> void {
        QMutexLocker locker(&g_logMutex);
        if (g_logFile) {
            QString oldName = g_logFile->fileName();
            g_logFile->close();
            g_logFile.reset();
            
            QString dateStr = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
            QString newName = QFileInfo(oldName).dir().filePath(QStringLiteral("quest-%1.log").arg(dateStr));
            
            if (QFile::exists(newName)) QFile::remove(newName);
            QFile::rename(oldName, newName);
        }
    });

    // Single Instance Check
#ifndef Q_OS_ANDROID
    // Android owns app lifetime: the system reuses one Activity and may start
    // spare processes (Samsung preload), so a desktop-style single-instance
    // handshake makes two Qt instances fight and kills the real one.
    QString serverName = QStringLiteral("QuesterSingleInstance");
    // Test/dev instances can run beside the real app via QUESTER_INSTANCE_SUFFIX
    if (const QString suffix = qEnvironmentVariable("QUESTER_INSTANCE_SUFFIX"); !suffix.isEmpty())
        serverName += QStringLiteral("-") + suffix;
    QString user = qgetenv("USER");
    if (user.isEmpty()) {
        serverName += QStringLiteral("-") + QString::number(getuid());
    } else {
        serverName += QStringLiteral("-") + user;
    }

    QLocalSocket socket;
    socket.connectToServer(serverName);
    if (socket.waitForConnected(SOCKET_TIMEOUT_MS)) {
        // Another instance is running
        socket.write("ACTIVATE");
        socket.waitForBytesWritten(WRITE_TIMEOUT_MS);
        socket.disconnectFromServer();
        return 0;
    }
#endif

#ifndef Q_OS_ANDROID
    // org.kde.desktop comes from qqc2-desktop-style, which is not part of the
    // Android packages; Android uses the default Qt Quick Controls style.  Where
    // the module is absent - a bundled build that ships Kirigami without
    // qqc2-desktop-style, e.g. PureDarwin - naming it as the style makes
    // QQmlApplicationEngine fail to load *any* Qt Quick Controls component
    // ("module \"org.kde.desktop\" is not installed"), so the window never
    // appears.  Only ask for a style that can actually be resolved.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        const QString moduleDir = QLibraryInfo::path(QLibraryInfo::QmlImportsPath)
            + QStringLiteral("/org/kde/desktop");
        if (QFileInfo::exists(moduleDir + QStringLiteral("/qmldir")))
            QQuickStyle::setStyle("org.kde.desktop");
    }
#endif

    QString iconPath;
#ifdef QT_QML_SOURCE_DIR
    iconPath = QStringLiteral(QT_QML_SOURCE_DIR) + "/resources/Quester.svg";
#endif
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("quester"), QIcon(iconPath)));

    QTranslator translator;
    const QStringList uiLanguages = QLocale::system().uiLanguages();
    for (const QString &locale : uiLanguages) {
        const QString baseName = QStringLiteral("Quester_") + QLocale(locale).name();
        if (translator.load(QStringLiteral(":/i18n/") + baseName)) {
            app.installTranslator(&translator);
            break;
        }
    }

    AudioVisualizer audioVisualizer;

    // Start Single Instance Server
    QQuickWindow *mainWindow = nullptr;
#ifndef Q_OS_ANDROID
    QLocalServer singleInstanceServer;
    QLocalServer::removeServer(serverName); // Clean up stale socket
    if (singleInstanceServer.listen(serverName)) {
        QObject::connect(&singleInstanceServer, &QLocalServer::newConnection, &app, [&singleInstanceServer, &mainWindow]() -> void {
            QLocalSocket *clientConnection = singleInstanceServer.nextPendingConnection();
            QObject::connect(clientConnection, &QLocalSocket::readyRead, [clientConnection, &mainWindow]() -> void {
                QByteArray data = clientConnection->readAll();
                if (data.startsWith("ACTIVATE")) {
                    if (auto *win = qobject_cast<QQuickWindow *>(mainWindow)) {
                        win->show();
                        win->raise();
                        win->requestActivate();
                    }
                }
            });
            QObject::connect(clientConnection, &QLocalSocket::disconnected, clientConnection, &QLocalSocket::deleteLater);
        });
    }
#endif

#if !defined(__APPLE__) && !defined(__ANDROID__)
    // MPRIS over D-Bus is Linux-only; macOS has no D-Bus session bus
    qRegisterMetaType<QList<QDBusObjectPath>>();
    qRegisterMetaType<QList<QVariantMap>>();
    qDBusRegisterMetaType<QList<QDBusObjectPath>>(); // NOLINT
    qDBusRegisterMetaType<QList<QVariantMap>>(); // NOLINT
    qRegisterMetaType<MprisPlaylist>("MprisPlaylist"); // NOLINT
    qDBusRegisterMetaType<MprisPlaylist>();
    qRegisterMetaType<QList<MprisPlaylist>>("QList<MprisPlaylist>");
    qDBusRegisterMetaType<QList<MprisPlaylist>>();
    qRegisterMetaType<MprisActivePlaylist>("MprisActivePlaylist");
    qDBusRegisterMetaType<MprisActivePlaylist>();
#endif

    // Apply command-line settings to QSettings for persistence
    QSettings settings("Quester", "Quester");
    if (!audioSource.isEmpty()) {
        settings.setValue("audioSource", audioSource);
        audioVisualizer.setAudioSource(audioSource);
    }

#if !defined(__APPLE__) && !defined(__ANDROID__)
    qmlRegisterUncreatableType<DBusService>("net.helltop.quester", 1, 0, "DBusService", "Enums");
#endif

    // Register backend types (not models)
    qmlRegisterType<LibraryDatabase>("net.helltop.quester", 1, 0, "LibraryDatabase");
    qmlRegisterType<TrackMetadata>("net.helltop.quester", 1, 0, "TrackMetadata");
    qmlRegisterType<MediaLibraryScanner>("net.helltop.quester", 1, 0, "MediaLibraryScanner");
    qmlRegisterType<CoverArtProvider>("net.helltop.quester", 1, 0, "CoverArtProvider");
    qmlRegisterType<MusicBrainzLookup>("net.helltop.quester", 1, 0, "MusicBrainzLookup");
    qmlRegisterType<MediaPlayerManager>("net.helltop.quester", 1, 0, "MediaPlayerManager");
    qmlRegisterType<QueueManager>("net.helltop.quester", 1, 0, "QueueManager");
    qmlRegisterType<PlaylistManager>("net.helltop.quester", 1, 0, "PlaylistManager");
    qmlRegisterType<AudioOutputSelector>("net.helltop.quester", 1, 0, "AudioOutputSelector");

    // Register SettingsWrapper
    qmlRegisterType<SettingsWrapper>("net.helltop.quester", 1, 0, "SettingsWrapper");

    // Decides per icon whether our theme color may be painted over the artwork
    // (see src/theming/icontint.h); outlives the engine that uses it.
    IconTint iconTint;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("theme"), new ThemeImageProvider); // NOLINT(cppcoreguidelines-owning-memory)
    engine.addImageProvider(QStringLiteral("blur"), new BlurImageProvider); // NOLINT(cppcoreguidelines-owning-memory)

    // Initialize new backend
    LibraryDatabase libraryDatabase;
    libraryDatabase.initialize();

    StatisticsManager statisticsManager;

    TrackMetadata trackMetadata;
    CoverArtProvider coverArtProvider;
    MediaLibraryScanner libraryScanner(&libraryDatabase, &coverArtProvider);
    MusicBrainzLookup musicBrainzLookup;
    JellyfinClient jellyfinClient(&libraryDatabase);
    // A restored-but-disconnected session (or a never-connected install) must
    // apply its visibility state at startup, not only on connection changes.
    libraryDatabase.setJellyfinVisible(jellyfinClient.connected());
    MediaPlayerManager mediaPlayerManager;
    QueueManager queueManager(&mediaPlayerManager, &libraryDatabase);
    PlaylistManager playlistManager(&libraryDatabase);
    AudioOutputSelector audioOutputSelector;

    // Connect player to queue manager
    mediaPlayerManager.setQueueManager(&queueManager);

    // Debug harness: start playback a few seconds after launch
    // (QUESTER_DEBUG_AUTOPLAY=1).  Apple builds have neither MPRIS nor a system
    // tray, and a Wayland session offers no way to inject input headlessly, so
    // this is how the audio pipeline gets exercised without a hand on the UI.
    // Pair it with a seeded "playbackQueue" setting or a scanned library.
    if (qEnvironmentVariableIsSet("QUESTER_DEBUG_AUTOPLAY")) {
        QTimer::singleShot(4000, &mediaPlayerManager, [&mediaPlayerManager, &queueManager]() {
            qInfo() << "DEBUG AUTOPLAY: queue count" << queueManager.count()
                    << "| state" << mediaPlayerManager.state() << "-> play()";
            mediaPlayerManager.play();

            // Watch the transport for half a minute: state, position and duration
            // once a second is what tells a stall apart from a silent-but-running
            // clock when nobody is looking at the screen.
            for (int i = 1; i <= 30; ++i) {
                QTimer::singleShot(1000 * i, &mediaPlayerManager, [&mediaPlayerManager, i]() {
                    qInfo() << "DEBUG TICK" << i << "state" << mediaPlayerManager.state()
                            << "position" << mediaPlayerManager.position()
                            << "duration" << mediaPlayerManager.duration();
                });
            }
        });
    }

    // Debug harness: drive the footer controls in order
    // (QUESTER_DEBUG_CONTROLS=1).  This is exactly what the unified player bar
    // calls, so pause/resume/seek/next/previous get exercised without a hand on
    // the UI.  Needs QUESTER_DEBUG_AUTOPLAY to have started something to drive.
    if (qEnvironmentVariableIsSet("QUESTER_DEBUG_AUTOPLAY")
        && qEnvironmentVariableIsSet("QUESTER_DEBUG_CONTROLS")) {
        struct Step { int ms; const char *what; };
        const Step steps[] = {
            {10000, "pause()"}, {13000, "play() (resume)"}, {16000, "seek(30000)"},
            {19000, "next()"}, {22000, "previous()"}, {25000, "seek(45000)"},
            {28000, "pause()"}, {31000, "play() (resume 2)"},
        };
        for (const Step &st : steps) {
            QTimer::singleShot(st.ms, &mediaPlayerManager, [&mediaPlayerManager, st]() {
                qInfo() << "DEBUG STEP" << st.what << "| before: state"
                        << mediaPlayerManager.state() << "pos" << mediaPlayerManager.position();
                const QByteArray what = st.what;
                if (what == "pause()")
                    mediaPlayerManager.pause();
                else if (what.startsWith("play()"))
                    mediaPlayerManager.play();
                else if (what == "next()")
                    mediaPlayerManager.next();
                else if (what == "previous()")
                    mediaPlayerManager.previous();
                else if (what.contains("seek(30000)"))
                    mediaPlayerManager.seek(30000);
                else if (what.contains("seek(45000)"))
                    mediaPlayerManager.seek(45000);
                qInfo() << "DEBUG STEP" << st.what << "| after: state"
                        << mediaPlayerManager.state() << "pos" << mediaPlayerManager.position();
            });
        }
    }

    // Create SettingsWrapper
    SettingsWrapper settingsWrapper;

    // Phone theme (Material You) on Android; inert elsewhere
    SystemTheme systemTheme;

#if !defined(__APPLE__) && !defined(__ANDROID__)
    // Create DBusService wired to new Qt Multimedia backend
    DBusService dbusService(&mediaPlayerManager, &queueManager, &playlistManager);
#endif

#if !defined(__APPLE__) && !defined(__ANDROID__)
    // System tray (KStatusNotifierItem); window is attached once QML loads
    TrayIcon trayIcon(nullptr, &mediaPlayerManager);
#endif

    // Create model instances
    QTrackModel trackModel(&libraryDatabase);
    QAlbumModel albumModel(&libraryDatabase);
    QArtistModel artistModel(&libraryDatabase);
    QQueueModel queueModel(&queueManager);
    QPlaylistModel playlistModel(&libraryDatabase);

    // A scan can drop files whose tracks were streaming-only mapping targets —
    // reconcile streaming rows against the fresh local library afterwards, and
    // refresh the models (sweep demotions/deletions don't emit per-row signals).
    QObject::connect(&libraryScanner, &MediaLibraryScanner::scanCompleted, &libraryDatabase,
                     [&libraryDatabase]() {
                         libraryDatabase.reconcileJellyfinTracks();
                         libraryDatabase.notifyLibraryChanged();
                     },
                     Qt::QueuedConnection);

    // Streaming rows hide while no Jellyfin session is active.
    QObject::connect(&jellyfinClient, &JellyfinClient::connectionChanged, &libraryDatabase,
                     [&libraryDatabase, &jellyfinClient]() {
                         libraryDatabase.setJellyfinVisible(jellyfinClient.connected());
                     });
    // Sync after the startup scan completes: the scan writes continuously for
    // minutes on large libraries, and both writers fighting over the database
    // starves one of them. (Rescans later coexist via busy timeouts.)
    if (libraryScanner.isScanning()) {
        // One-shot: whichever fires first disconnects both and starts the sync.
        QObject::connect(&libraryScanner, &MediaLibraryScanner::scanCompleted, &jellyfinClient,
                         [&libraryScanner, &jellyfinClient]() {
                             QObject::disconnect(&libraryScanner, &MediaLibraryScanner::scanCompleted,
                                                 &jellyfinClient, nullptr);
                             QObject::disconnect(&libraryScanner, &MediaLibraryScanner::scanCancelled,
                                                 &jellyfinClient, nullptr);
                             jellyfinClient.syncLibrary();
                         },
                         Qt::QueuedConnection);
        QObject::connect(&libraryScanner, &MediaLibraryScanner::scanCancelled, &jellyfinClient,
                         [&libraryScanner, &jellyfinClient]() {
                             QObject::disconnect(&libraryScanner, &MediaLibraryScanner::scanCompleted,
                                                 &jellyfinClient, nullptr);
                             QObject::disconnect(&libraryScanner, &MediaLibraryScanner::scanCancelled,
                                                 &jellyfinClient, nullptr);
                             jellyfinClient.syncLibrary();
                         },
                         Qt::QueuedConnection);
    } else {
        QTimer::singleShot(500, &jellyfinClient, &JellyfinClient::syncLibrary);
    }

    QObject::connect(&playlistManager, &PlaylistManager::playlistCreated, &playlistModel,
                     [&playlistModel](qint64, const QString &) { playlistModel.refresh(); },
                     Qt::QueuedConnection);
    QObject::connect(&playlistManager, &PlaylistManager::playlistUpdated, &playlistModel,
                     [&playlistModel](qint64) { playlistModel.refresh(); }, Qt::QueuedConnection);
    QObject::connect(&playlistManager, &PlaylistManager::playlistDeleted, &playlistModel,
                     [&playlistModel](qint64) { playlistModel.refresh(); }, Qt::QueuedConnection);
    QObject::connect(&playlistManager, &PlaylistManager::playlistTracksChanged, &playlistModel,
                     [&playlistModel](qint64) { playlistModel.refresh(); }, Qt::QueuedConnection);

    // Register singletons for QML access (proper Qt 6 way)
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "LibraryDatabase", &libraryDatabase);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "TrackMetadata", &trackMetadata);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "MediaLibraryScanner", &libraryScanner);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "CoverArtProvider", &coverArtProvider);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "MusicBrainzLookup", &musicBrainzLookup);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "JellyfinClient", &jellyfinClient);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "MediaPlayerManager", &mediaPlayerManager);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "QueueManager", &queueManager);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "PlaylistManager", &playlistManager);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "AudioOutputSelector", &audioOutputSelector);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "SettingsWrapper", &settingsWrapper);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "StatisticsManager", &statisticsManager);
    qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "SystemTheme", &systemTheme);

    // Re-read the phone's wallpaper colors / night mode whenever the app
    // comes to the foreground (covers a wallpaper change while backgrounded).
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &systemTheme,
                     [&systemTheme](Qt::ApplicationState state) {
                         if (state == Qt::ApplicationActive)
                             systemTheme.refresh();
                     });

    // Set context properties for QML (models as context properties)
#if !defined(__APPLE__) && !defined(__ANDROID__)
    engine.rootContext()->setContextProperty(QStringLiteral("dbusService"), &dbusService);
#endif
    engine.rootContext()->setContextProperty(QStringLiteral("AudioVisualizer"), &audioVisualizer);
    engine.rootContext()->setContextProperty(QStringLiteral("libraryDatabase"), &libraryDatabase);
    engine.rootContext()->setContextProperty(QStringLiteral("trackMetadata"), &trackMetadata);
    engine.rootContext()->setContextProperty(QStringLiteral("libraryScanner"), &libraryScanner);
    engine.rootContext()->setContextProperty(QStringLiteral("coverArtProvider"), &coverArtProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("musicBrainzLookup"), &musicBrainzLookup);
    engine.rootContext()->setContextProperty(QStringLiteral("jellyfinClient"), &jellyfinClient);
    engine.rootContext()->setContextProperty(QStringLiteral("mediaPlayerManager"), &mediaPlayerManager);
    engine.rootContext()->setContextProperty(QStringLiteral("queueManager"), &queueManager);
    engine.rootContext()->setContextProperty(QStringLiteral("playlistManager"), &playlistManager);
    engine.rootContext()->setContextProperty(QStringLiteral("audioOutputSelector"), &audioOutputSelector);
    engine.rootContext()->setContextProperty(QStringLiteral("startView"), startView);
    engine.rootContext()->setContextProperty(QStringLiteral("startViewMode"), startViewMode);
    engine.rootContext()->setContextProperty(QStringLiteral("startMinimized"), startMinimized);
    engine.rootContext()->setContextProperty(QStringLiteral("startFullscreen"), startFullscreen);
#ifdef NDEBUG
    engine.rootContext()->setContextProperty(QStringLiteral("debugBuild"), false);
#else
    engine.rootContext()->setContextProperty(QStringLiteral("debugBuild"), true);
#endif

    // Settings
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settingsWrapper);

    // Material Symbols font family for QML glyph icons (empty off Android,
    // where the font is not bundled — those builds use the icon theme).
    QString materialSymbolsFamily;
#ifdef Q_OS_ANDROID
    const int fontId = QFontDatabase::addApplicationFont(
        QStringLiteral("assets:/fonts/MaterialSymbolsOutlined.ttf"));
    if (fontId >= 0) {
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        if (!families.isEmpty())
            materialSymbolsFamily = families.first();
        else
            qWarning("quester: Material Symbols font loaded but has no family");
    } else {
        qWarning("quester: failed to load assets:/fonts/MaterialSymbolsOutlined.ttf");
    }
#endif
    engine.rootContext()->setContextProperty(QStringLiteral("materialSymbolsFamily"), materialSymbolsFamily);

    // True when no Qt Quick Controls platform theme is available (PureDarwin:
    // no org.kde.desktop, no system palette).  QML then uses its own designed
    // fallback colors instead of the style defaults.
    engine.rootContext()->setContextProperty(
        QStringLiteral("noPlatformTheme"),
        qEnvironmentVariableIsSet("QUESTER_NO_PLATFORM_THEME"));

    // Whether `icon.color` may be set, measured from the artwork itself:
    // QQuickIconImage fills the whole alpha silhouette with that color
    // (CompositionMode_SourceIn), which is right for monochrome symbolic art and
    // flattens a colorful or duotone desktop icon into a solid disc.  The theme
    // name is not enough to tell the two apart, because a name a desktop theme
    // does not answer falls through its Inherits chain: the chrome therefore uses
    // names every theme ships as its own artwork, and only monochrome results -
    // our bundled theme, or a fall-through - get tinted.
    engine.rootContext()->setContextProperty(QStringLiteral("iconTint"), &iconTint);

    // Model context properties (aliased for QML compatibility)
    // Default music directory
    const QString defaultMusicDir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    engine.rootContext()->setContextProperty(QStringLiteral("defaultMusicDir"), defaultMusicDir);
    engine.rootContext()->setContextProperty(QStringLiteral("trackModel"), &trackModel);
    engine.rootContext()->setContextProperty(QStringLiteral("albumModel"), &albumModel);
    engine.rootContext()->setContextProperty(QStringLiteral("artistModel"), &artistModel);
    engine.rootContext()->setContextProperty(QStringLiteral("queueModel"), &queueModel);
    engine.rootContext()->setContextProperty(QStringLiteral("playlistModel"), &playlistModel);
    // Aliases for QML compatibility
    engine.rootContext()->setContextProperty(QStringLiteral("qQueueModel"), &queueModel);
    engine.rootContext()->setContextProperty(QStringLiteral("qPlaylistModel"), &playlistModel);

    // Now playing info
    engine.rootContext()->setContextProperty(QStringLiteral("nowPlayingTitle"), "");
    engine.rootContext()->setContextProperty(QStringLiteral("nowPlayingArtist"), "");

    // Connect mediaPlayerManager signals to update now playing info
    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::currentMetadataChanged, [&]() {
        engine.rootContext()->setContextProperty(QStringLiteral("nowPlayingTitle"), mediaPlayerManager.currentMetadata().value("title").toString());
        engine.rootContext()->setContextProperty(QStringLiteral("nowPlayingArtist"), mediaPlayerManager.currentMetadata().value("artist").toString());
    });

    // Play logging. StatisticsManager writes the local play_history table that
    // Wrapped reads (and forwards to ListenBrainz / Last.fm), but nothing has
    // called it since the player was refactored into MediaPlayerManager, so
    // Wrapped came up empty. A listen counts once it has been heard for at
    // least 30 s, which is Last.fm's scrobble rule.
    //
    // The listen is booked the moment it crosses that line, not when the track
    // ends: Android kills backgrounded processes with SIGKILL (the foreground
    // service makes it unlikely, not impossible), so anything still pending at
    // the end of a track would be lost. Flush points are kept for the same
    // reason on desktop, where a window close is not an orderly quit either.
    // Least a track must be heard to count as a listen.
    constexpr qint64 kScrobbleMinListenMs = 30000;
    struct PendingPlay {
        QString artist;
        QString title;
        QString album;
        QString uri;
        qint64 trackId = -1;
        qint64 durationMs = 0;
        qint64 heardMs = 0;
        QElapsedTimer clock;
        bool running = false;
        bool logged = false;
    };
    auto pendingPlay = std::make_shared<PendingPlay>();

    // Time actually heard, including the stretch since the last accounting.
    auto settleHeardMs = [pendingPlay]() {
        if (pendingPlay->running) {
            pendingPlay->heardMs += pendingPlay->clock.elapsed();
            pendingPlay->running = false;
        }
        return pendingPlay->heardMs;
    };
    // Writes the row once per track. `trackOver` marks a point where the listen
    // cannot grow any more, so the record is dropped instead of left to accrue.
    auto bookPendingPlay = [pendingPlay, settleHeardMs, &statisticsManager, &libraryDatabase](bool trackOver) {
        const qint64 heardMs = settleHeardMs();
        if (pendingPlay->logged || pendingPlay->title.isEmpty() || heardMs < kScrobbleMinListenMs) {
            if (trackOver)
                *pendingPlay = PendingPlay();
            return;
        }
        pendingPlay->logged = true;
        statisticsManager.logPlay(pendingPlay->artist, pendingPlay->title, pendingPlay->album,
                                  pendingPlay->uri, heardMs);
        if (pendingPlay->trackId >= 0)
            libraryDatabase.incrementPlayCount(pendingPlay->trackId);
        if (trackOver)
            *pendingPlay = PendingPlay();
    };
    // Same track, same listen: the Android stream-recovery path re Prepares the
    // URI it was already playing, which re-fires this signal. Re-starting the
    // clock there would split one listen in two and double-count the row. A
    // genuine repeat is different because finishing a track clears the record
    // (see the aboutToFinish handler), so the next play of it arrives as new.
    auto isSamePlay = [pendingPlay](const QString &uri, const QString &title) {
        return !title.isEmpty() && title == pendingPlay->title && uri == pendingPlay->uri;
    };

    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::currentMediaChanged,
                     [bookPendingPlay, isSamePlay, pendingPlay, &statisticsManager, &mediaPlayerManager](
                         const QUrl &url, const QVariantMap &meta) {
                         const QString uri = url.isValid()
                             ? url.toString()
                             : meta.value(QStringLiteral("filePath")).toString();
                         const QString title = meta.value(QStringLiteral("title")).toString();
                         if (isSamePlay(uri, title))
                             return;
                         bookPendingPlay(true);
                         pendingPlay->artist = meta.value(QStringLiteral("artist")).toString();
                         pendingPlay->title = title;
                         pendingPlay->album = meta.value(QStringLiteral("album")).toString();
                         pendingPlay->uri = uri;
                         pendingPlay->trackId = meta.value(QStringLiteral("trackId")).toLongLong();
                         pendingPlay->durationMs = meta.value(QStringLiteral("duration")).toLongLong();
                         if (pendingPlay->title.isEmpty())
                             return;
                         statisticsManager.submitPlayingNow(pendingPlay->artist, pendingPlay->title,
                                                            pendingPlay->album, pendingPlay->durationMs);
                         if (mediaPlayerManager.state() == MediaPlayerManager::PlaybackState::Playing) {
                             pendingPlay->clock.restart();
                             pendingPlay->running = true;
                         }
                     });
    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::stateChanged,
                     [pendingPlay, &mediaPlayerManager]() {
        const bool playing =
            mediaPlayerManager.state() == MediaPlayerManager::PlaybackState::Playing;
        if (playing && !pendingPlay->running) {
            pendingPlay->clock.restart();
            pendingPlay->running = true;
        } else if (!playing && pendingPlay->running) {
            pendingPlay->heardMs += pendingPlay->clock.elapsed();
            pendingPlay->running = false;
        }
    });
    // The visualizer can draw from the audio it decodes itself, which is the only
    // source a platform without loopback capture has (PureDarwin: no input device,
    // no PulseAudio or PipeWire monitor).  It then has to be told what is playing
    // and where the listener is; the tap paces itself against that.
    auto feedVisualizerTap = [&mediaPlayerManager, &audioVisualizer]() {
        const bool audible =
            mediaPlayerManager.state() == MediaPlayerManager::PlaybackState::Playing;
        // A resume can re-point the player without announcing a new media, and the
        // view is often opened before anything plays.  Whenever the tap still has
        // nothing to decode, take what the player is holding right now.
        if (!audioVisualizer.tapMedia().isValid())
            audioVisualizer.setTapMedia(mediaPlayerManager.resolvedSource(),
                                        mediaPlayerManager.position());
        audioVisualizer.followPlayback(mediaPlayerManager.position(), audible);
    };
    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::currentMediaChanged, &audioVisualizer,
                     [&mediaPlayerManager, &audioVisualizer](const QUrl &url, const QVariantMap &meta) {
                         const QUrl source = url.isValid()
                             ? url
                             : QUrl::fromLocalFile(meta.value(QStringLiteral("filePath")).toString());
                         audioVisualizer.setTapMedia(source, mediaPlayerManager.position());
                     });
    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::positionChanged, &audioVisualizer,
                     feedVisualizerTap);
    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::stateChanged, &audioVisualizer,
                     feedVisualizerTap);

    QObject::connect(&mediaPlayerManager, &MediaPlayerManager::aboutToFinish,
                     [bookPendingPlay, pendingPlay, &settleHeardMs]() {
                         // Reached the end: credit the whole track even if the
                         // position signal never caught up with the duration.
                         settleHeardMs();
                         if (pendingPlay->durationMs > pendingPlay->heardMs)
                             pendingPlay->heardMs = pendingPlay->durationMs;
                         bookPendingPlay(true);
                     });
    // Book every still-running listen that has crossed the line. One tick per
    // play is the whole cost; nothing is submitted twice because the row is
    // written at most once per track (see bookPendingPlay).
    QTimer playCreditor;
    playCreditor.setInterval(5000);
    QObject::connect(&playCreditor, &QTimer::timeout, [pendingPlay, bookPendingPlay]() {
        if (pendingPlay->running && !pendingPlay->logged
            && pendingPlay->heardMs + pendingPlay->clock.elapsed() >= kScrobbleMinListenMs)
            bookPendingPlay(false);
    });
    playCreditor.start();
    // Android delivers no aboutToQuit when it reclaims the process, and the
    // foreground-service path stops the player, so settle on every loss of the
    // foreground as well.
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app,
                     [bookPendingPlay](Qt::ApplicationState state) {
                         if (state != Qt::ApplicationActive)
                             bookPendingPlay(false);
                     });
    // Flush the last listen on exit, before the database is closed.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [bookPendingPlay]() {
        bookPendingPlay(true);
    });

    const QUrl url(u"qrc:/qml/net/helltop/quester/qml/main.qml"_s);

    // System theme: refresh once the QML engine is up (activity fully started)
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &systemTheme,
                     [&systemTheme]() { systemTheme.refresh(); }, Qt::QueuedConnection);

    // Android can hand Qt a window sized for the orientation the app *launched*
    // in when the phone turns before the platform screen exists (Qt caches the
    // first size and drops later ones), which leaves the whole UI laid out for
    // landscape on a portrait phone until the app is restarted. Re-assert the
    // activity's real layout size, and retint the system bars now that a window
    // exists to tint; repeat while the first frames settle.
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app,
                     [&app, &systemTheme, url](QObject *obj, const QUrl &objUrl) {
                         if (!obj || objUrl != url)
                             return;
                         const QList<int> settleMs = {0, 150, 600, 1500};
                         for (int ms : settleMs) {
                             QTimer::singleShot(ms, &app, [&systemTheme]() {
                                 questerReconcileAndroidWindowSize();
                                 systemTheme.refresh();
                             });
                         }
                     }, Qt::QueuedConnection);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app,
                     []() {
                         if (qApp->applicationState() == Qt::ApplicationActive)
                             questerReconcileAndroidWindowSize();
                     });

    // Start library scan on startup (background)
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &libraryScanner, [&libraryScanner]() {
        // Get watch directories from settings
        QSettings settings("Quester", "Quester");
        QStringList dirs = settings.value("library/watchDirectories").toStringList();
        if (dirs.isEmpty()) {
            // Default to XDG Music directory
            dirs << QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
            settings.setValue("library/watchDirectories", dirs);
        }
        libraryScanner.scanDirectories(dirs);
    }, Qt::QueuedConnection);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreated,
        &app,
        [&mainWindow,
#if !defined(__APPLE__) && !defined(__ANDROID__)
         &trayIcon,
#endif
         &albumModel, &artistModel, url
#if !defined(__APPLE__) && !defined(__ANDROID__)
         , &dbusService
#endif
        ](QObject *obj, const QUrl &objUrl) -> void {
            if (!obj && url == objUrl) {
                QCoreApplication::exit(-1);
                return;
            }
            if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
                mainWindow = win;
#if !defined(__APPLE__) && !defined(__ANDROID__)
                dbusService.setWindow(win);
#endif
#if !defined(__APPLE__) && !defined(__ANDROID__)
                trayIcon.setWindow(win);
#endif

                // Debug: offscreen screenshot capture of every view
                // (QUESTER_SHOTS_DIR=/path/to/dir, optional QUESTER_SHOTS_SIZE=WxH).
                if (!qEnvironmentVariableIsEmpty("QUESTER_SHOTS_DIR")) {
                    const QString shotsDir = qEnvironmentVariable("QUESTER_SHOTS_DIR");
                    QDir().mkpath(shotsDir);
                    QQuickItem *coverFlow = win->findChild<QQuickItem *>(QStringLiteral("coverFlow"));
                    const QByteArray size = qEnvironmentVariable("QUESTER_SHOTS_SIZE").toUtf8();
                    if (size.contains('x')) {
                        const QList<QByteArray> wh = size.split('x');
                        win->setWidth(wh.value(0).toInt());
                        win->setHeight(wh.value(1).toInt());
                        qDebug() << "SHOT: window resized to" << win->width() << "x" << win->height();
                    }
                    // grabWindow() works on the offscreen/software path used for the
                    // visual gate, but a platform build may lack the writer or the
                    // window may never render, so report which one and try JPG.
                    const auto saveShot = [win, shotsDir](const QString &label) {
                        const QImage img = win->grabWindow();
                        const QString path = shotsDir + "/shot_" + label + ".png";
                        if (!img.isNull() && img.save(path)) {
                            qDebug() << "SHOT SAVED:" << path;
                            return;
                        }
                        qWarning() << "SHOT FAILED:" << path
                                   << "| isNull:" << img.isNull()
                                   << "| size:" << img.size()
                                   << "| visible:" << win->isVisible()
                                   << "| writers:" << QImageWriter::supportedImageFormats();
                        const QString alt = shotsDir + "/shot_" + label + ".jpg";
                        if (!img.isNull() && img.save(alt, "JPG", 95))
                            qDebug() << "SHOT SAVED (jpg fallback):" << alt;
                    };
                    struct Shot { QString label; QString mode; QString state; };
                    // Seven states, library modes broken out. albumDetailView and settingsView
                    // are entered with no selection: the chrome is what is under test.
                    const QList<Shot> shots = {
                        {QStringLiteral("libraryView_tracks"), QStringLiteral("tracks"), QString()},
                        {QStringLiteral("libraryView_grid"), QStringLiteral("grid"), QString()},
                        {QStringLiteral("libraryView_artists"), QStringLiteral("artists"), QString()},
                        {QStringLiteral("queueView"), QString(), QStringLiteral("queueView")},
                        {QStringLiteral("visualizerView"), QString(), QStringLiteral("visualizerView")},
                        {QStringLiteral("playlistsView"), QString(), QStringLiteral("playlistsView")},
                        {QStringLiteral("wrappedView"), QString(), QStringLiteral("wrappedView")},
                        {QStringLiteral("albumDetailView"), QString(), QStringLiteral("albumDetailView")},
                        {QStringLiteral("settingsView"), QString(), QStringLiteral("settingsView")},
                    };
                    int ms = 1500;
                    for (const Shot &shot : shots) {
                        const QString label = shot.label;
                        const QString mode = shot.mode;
                        const QString state = shot.state;
                        QTimer::singleShot(ms, win, [coverFlow, win, &albumModel, &artistModel,
                                                     mode, state, label]() {
                            if (coverFlow) {
                                if (!mode.isEmpty())
                                    coverFlow->setProperty("viewMode", mode);
                                if (!state.isEmpty())
                                    coverFlow->setProperty("state", state);
                            }
                            QObject *queueModel =
                                win->findChild<QObject *>(QStringLiteral("queueTracksModel"));
                            qDebug() << "SHOT:" << label
                                     << "| state:" << (coverFlow ? coverFlow->property("state").toString()
                                                                 : QStringLiteral("no coverFlow"))
                                     << "| albumModel rows:" << albumModel.rowCount()
                                     << "| artistModel rows:" << artistModel.rowCount()
                                     << "| queue rows:"
                                     << (queueModel ? queueModel->property("count").toString()
                                                    : QStringLiteral("n/a"));
                        });
                        ms += 1200;
                        QTimer::singleShot(ms, win, [saveShot, label]() { saveShot(label); });
                        ms += 300;
                    }
                    // Global drawer: on macOS/PD this is Kirigami's menu mode, whose
                    // entries take the style's own palette rather than the app's.
                    QTimer::singleShot(ms, win, [win]() {
                        const QVariant drawer = win->property("globalDrawer");
                        if (auto *obj = qvariant_cast<QObject *>(drawer)) {
                            qDebug() << "DRAWER isMenu:" << obj->property("isMenu")
                                     << "| handleVisible:" << obj->property("handleVisible")
                                     << "| opened:" << obj->property("opened").toBool();
                            QMetaObject::invokeMethod(obj, "open");
                        } else {
                            qDebug() << "DRAWER not found";
                        }
                    });
                    ms += 1500;
                    QTimer::singleShot(ms, win, [saveShot]() { saveShot(QStringLiteral("drawer")); });
                    QTimer::singleShot(ms + 300, win, []() { QCoreApplication::exit(0); });
                }

                // Debug: exercise the view-navigation model (QUESTER_NAV_PROBE=1).
                // Prints "NAV-PROBE <label>: state=<state> previousView=<previousView>" after
                // each scripted step, so Back's target can be checked without a human click.
                if (!qEnvironmentVariableIsEmpty("QUESTER_NAV_PROBE")) {
                    QQuickItem *coverFlow = win->findChild<QQuickItem *>(QStringLiteral("coverFlow"));
                    QObject *albumDetail = win->findChild<QObject *>(QStringLiteral("albumDetailView"));
                    const auto goView = [coverFlow](const char *name) {
                        if (!coverFlow)
                            return;
                        if (!QMetaObject::invokeMethod(coverFlow, "goView",
                                        Q_ARG(QVariant, QString::fromLatin1(name))))
                            qWarning() << "NAV-PROBE invoke failed: goView" << name;
                    };
                    const auto goBack = [coverFlow]() {
                        if (!coverFlow)
                            return;
                        if (!QMetaObject::invokeMethod(coverFlow, "goBack"))
                            qWarning() << "NAV-PROBE invoke failed: goBack";
                    };
                    struct Step {
                        QString label;
                        std::function<void()> run;
                        bool showAlbum = false;
                    };
                    QList<Step> steps;
                    const auto add = [&steps](const char *label, std::function<void()> run,
                                              bool showAlbum = false) {
                        steps.append(Step{QString::fromLatin1(label), std::move(run), showAlbum});
                    };
                    add("cold-start", []() {});
                    add("drill-album", [goView]() { goView("albumDetailView"); });
                    add("drill-settings", [goView]() { goView("settingsView"); });
                    add("back-1", goBack);
                    add("back-2", goBack);
                    // Back with nothing recorded beyond one level: the slot is consumed by the
                    // first press, so the second must still land on libraryView.
                    add("cold-fallback-a", [goView]() { goView("queueView"); });
                    add("cold-fallback-b", goBack);
                    add("cold-fallback-c", goBack);
                    add("back-at-root", goBack);
                    add("double-back-a", [goView]() { goView("wrappedView"); });
                    add("double-back-b", goBack);
                    add("double-back-c", goBack);
                    // The queue <-> visualizer tap is a sibling switch: it must not record.
                    add("sibling-toggle", [win, goView]() {
                        goView("queueView");
                        QMetaObject::invokeMethod(win, "toggleQueueVisualizer");
                    });
                    // openPlaylists must record through goView, not its own slot.
                    add("playlists-a", [coverFlow, goView]() {
                        goView("libraryView");
                        QMetaObject::invokeMethod(coverFlow, "openPlaylists");
                    });
                    add("playlists-b", goBack);
                    // The no-art / empty-queue early return of animateAlbumArtIntoFlow still
                    // has to record, or Back from the visualizer is stranded.
                    add("art-early-return", [win, goView]() {
                        goView("libraryView");
                        QMetaObject::invokeMethod(win, "animateAlbumArtIntoFlow",
                                                  Q_ARG(QVariant, QVariant()));
                    });
                    add("early-return-back", goBack);
                    // Album detail round trip: Back must land there with its selection
                    // still set, and leaving it must clear the selection.
                    add("detail-setup", [albumDetail, goView]() {
                        goView("libraryView");
                        if (!albumDetail) {
                            qWarning() << "NAV-PROBE albumDetailView NOT FOUND";
                            return;
                        }
                        QVariantMap album;
                        album.insert(QStringLiteral("title"), QStringLiteral("Probe Album"));
                        albumDetail->setProperty("selectedAlbum", album);
                    });
                    add("detail-a", [goView]() { goView("albumDetailView"); }, true);
                    add("detail-b", [goView]() { goView("settingsView"); }, true);
                    add("detail-c", goBack, true);
                    add("detail-d", goBack, true);
                    int ms = 1200;
                    for (const auto &step : steps) {
                        const QString label = step.label;
                        const std::function<void()> run = step.run;
                        const bool showAlbum = step.showAlbum;
                        QTimer::singleShot(ms, win, [coverFlow, albumDetail, label, run, showAlbum]() {
                            run();
                            if (!coverFlow) {
                                qWarning() << "NAV-PROBE coverFlow NOT FOUND";
                                return;
                            }
                            QString line = QStringLiteral("NAV-PROBE %1: state=%2 previousView=%3")
                                .arg(label, coverFlow->property("state").toString(),
                                     coverFlow->property("previousView").toString());
                            if (showAlbum)
                                line += (albumDetail && !albumDetail->property("selectedAlbum").isNull())
                                    ? QStringLiteral(" selectedAlbum=set")
                                    : QStringLiteral(" selectedAlbum=null");
                            qDebug().noquote() << line;
                        });
                        ms += 300;
                    }
                    QTimer::singleShot(ms + 400, win, []() { QCoreApplication::exit(0); });
                }
            }
        },
        Qt::QueuedConnection);

    QObject::connect(&app, &QCoreApplication::aboutToQuit, &audioVisualizer, &AudioVisualizer::stop);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &libraryScanner, &MediaLibraryScanner::cancel);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &queueManager, &QueueManager::saveQueue);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &libraryDatabase, &LibraryDatabase::close);

    engine.load(url);

    // Debug: capture the window every time the desktop appearance changes, so a
    // live light/dark flip is verifiable without anyone watching the window (shot
    // names carry the resolved mode). Off by default and separate from
    // QUESTER_SHOTS_DIR: on PureDarwin's Vulkan path a grab taken while the style
    // is being rebuilt stalls the render loop after a couple of frames, so the
    // startup shot set must not opt into it.
    if (!qEnvironmentVariableIsEmpty("QUESTER_SHOTS_DIR")
        && !qEnvironmentVariableIsEmpty("QUESTER_LIVE_SHOTS")) {
        const QString shotsDir = qEnvironmentVariable("QUESTER_SHOTS_DIR");
        QObject::connect(&systemTheme, &SystemTheme::schemeChanged, &app,
                         [&app, shotsDir, &mainWindow, &systemTheme]() {
                             QTimer::singleShot(400, &app, [shotsDir, &mainWindow, &systemTheme]() {
                                 if (mainWindow == nullptr)
                                     return;
                                 static int flip = 0;
                                 const QString path =
                                     QStringLiteral("%1/live_%2_%3.png")
                                         .arg(shotsDir)
                                         .arg(systemTheme.colorSchemeDark() ? QStringLiteral("dark")
                                                                            : QStringLiteral("light"))
                                         .arg(++flip);
                                 const QImage img = mainWindow->grabWindow();
                                 if (!img.isNull() && img.save(path))
                                     qDebug() << "LIVE SHOT SAVED:" << path;
                                 else
                                     qWarning() << "LIVE SHOT FAILED:" << path << "isNull:" << img.isNull();
                             });
                         });
    }

    // Debug: poll visualizer magnitudes (QUESTER_VIZ_PROBE=1)
    if (!qEnvironmentVariableIsEmpty("QUESTER_VIZ_PROBE")) {
        qDebug() << "VIZ-PROBE installed";
        auto *probeTimer = new QTimer(&app); // heap: must outlive this scope
        QObject::connect(probeTimer, &QTimer::timeout, [&audioVisualizer, &mediaPlayerManager]() {
            const QList<qreal> mags = audioVisualizer.magnitudes();
            qreal maxMag = 0;
            int nonzero = 0;
            for (qreal m : mags) {
                if (m > maxMag) maxMag = m;
                if (m > 0.001) ++nonzero;
            }
            const QVariantMap meta = mediaPlayerManager.currentMetadata();
            qDebug() << "VIZ-PROBE active:" << audioVisualizer.active()
                     << "bars:" << mags.size()
                     << "nonzero:" << nonzero
                     << "max:" << maxMag
                     << "| state:" << static_cast<int>(mediaPlayerManager.state())
                     << "pos:" << mediaPlayerManager.position()
                     << "tap:" << audioVisualizer.tapMedia().toString()
                     << "| now playing:" << meta.value("title").toString()
                     << "| cover:" << meta.value("coverArtPath").toString();
        });
        probeTimer->start(700);
    }

    // Debug: apply a library filter as the "Filter current view" field would
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_FILTER")) {
        const QString filterText = qEnvironmentVariable("QUESTER_TEST_FILTER");
        QTimer::singleShot(1200, &app, [&albumModel, &artistModel, filterText]() {
            albumModel.setSearchQuery(filterText);
            artistModel.setSearchQuery(filterText);
            if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_ARTIST"))
                albumModel.setArtistFilter(qEnvironmentVariable("QUESTER_TEST_ARTIST"));
            qDebug() << "TEST-FILTER applied:" << filterText;
        });
    }

    // Debug: simulate a UI album play (playNowList with the album's tracks)
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_ALBUM")) {
        const QString albumName = qEnvironmentVariable("QUESTER_TEST_ALBUM");
        QTimer::singleShot(4000, &app, [&libraryDatabase, &queueManager, albumName]() {
            const QVariantList tracks = libraryDatabase.getTracksByAlbum(albumName, QString(), -1, 0);
            QVariantList items;
            for (const QVariant &v : tracks) {
                QVariantMap t = v.toMap();
                QVariantMap item;
                item["title"] = t.value("title");
                item["artist"] = t.value("artist");
                item["album"] = t.value("album");
                item["coverArtPath"] = t.value("coverArtPath");
                item["duration"] = t.value("duration");
                item["filePath"] = t.value("filePath");
                item["trackId"] = t.value("id");
                items.append(item);
            }
            const bool ok = QMetaObject::invokeMethod(&queueManager, "playNowList",
                                      Q_ARG(QVariantList, items));
            qDebug() << "TEST-ALBUM playNowList:" << albumName
                     << "| tracks:" << items.size()
                     << "| invoked:" << ok
                     << "| queue count after:" << queueManager.count();
        });
    }

    // Debug: simulate right-click "Add to Queue" of a single track
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_ADDTRACK")) {
        const QString addQuery = qEnvironmentVariable("QUESTER_TEST_ADDTRACK");
        QTimer::singleShot(7000, &app, [&libraryDatabase, &queueManager, addQuery]() {
            // "Artist|Album|Title" or "Artist|Title" disambiguates;
            // plain "Title" requires a unique match
            const QStringList parts = addQuery.split('|');
            const QString wantTitle = parts.last().trimmed();
            const QString wantArtist = parts.size() >= 2 ? parts.first().trimmed() : QString();
            const QString wantAlbum = parts.size() >= 3 ? parts.at(1).trimmed() : QString();
            const QVariantList results = libraryDatabase.searchTracks(wantTitle, 1000);
            QVariantMap meta;
            int exactTitleHits = 0;
            for (const QVariant &v : results) {
                const QVariantMap m = v.toMap();
                if (m.value("title").toString().compare(wantTitle, Qt::CaseInsensitive) != 0)
                    continue;
                ++exactTitleHits;
                const bool artistOk = wantArtist.isEmpty()
                    || m.value("artist").toString().compare(wantArtist, Qt::CaseInsensitive) == 0;
                const bool albumOk = wantAlbum.isEmpty()
                    || m.value("album").toString().compare(wantAlbum, Qt::CaseInsensitive) == 0;
                if (artistOk && albumOk) {
                    meta = m;
                    break;
                }
            }
            if (meta.isEmpty()) {
                qWarning() << "TEST-ADDTRACK: no match for" << addQuery
                           << "| exact title hits:" << exactTitleHits;
                return;
            }
            QMetaObject::invokeMethod(&queueManager, "addToQueue",
                                      Q_ARG(QUrl, QUrl::fromLocalFile(meta.value("filePath").toString())),
                                      Q_ARG(QVariantMap, meta));
            qDebug() << "TEST-ADDTRACK added:" << meta.value("title").toString()
                     << "|" << meta.value("artist").toString()
                     << "|" << meta.value("album").toString()
                     << "| queue count now:" << queueManager.count();
        });
    }

    // Debug: simulate clicking an artist in the artists view
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_ARTISTCLICK")) {
        const QString artistName = qEnvironmentVariable("QUESTER_TEST_ARTISTCLICK");
        QTimer::singleShot(5000, &app, [&engine, artistName]() {
            const QList<QObject *> roots = engine.rootObjects();
            if (roots.isEmpty()) return;
            QVariant ret;
            const bool ok = QMetaObject::invokeMethod(roots.first(), "openArtistView",
                                                      Q_RETURN_ARG(QVariant, ret),
                                                      Q_ARG(QVariant, artistName));
            qDebug() << "TEST-ARTISTCLICK openArtistView(" << artistName << ") invoked:" << ok;
        });
    }

    // Debug: press play without a session bus.  PureDarwin runs no D-Bus daemon, so a
    // test driven over ssh cannot reach MPRIS to start playback; this does in-process
    // what the play button does, with whatever the restored session is holding.
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_PLAY")) {
        QTimer::singleShot(2500, &app, [&mediaPlayerManager]() {
            qDebug() << "TEST-PLAY resuming:" << mediaPlayerManager.resolvedSource();
            mediaPlayerManager.play();
        });
    }

    // Debug: simulate a UI play (playNow with full library metadata)
    if (!qEnvironmentVariableIsEmpty("QUESTER_TEST_TRACK")) {
        const QString trackQuery = qEnvironmentVariable("QUESTER_TEST_TRACK");
        QTimer::singleShot(4000, &app, [&libraryDatabase, &queueManager, trackQuery]() {
            const QVariantList results = libraryDatabase.searchTracks(trackQuery, 20);
            QVariantMap meta;
            for (const QVariant &v : results) {
                const QVariantMap m = v.toMap();
                if (m.value("title").toString().compare(trackQuery, Qt::CaseInsensitive) == 0) {
                    meta = m;
                    break;
                }
            }
            if (meta.isEmpty()) {
                qWarning() << "TEST-TRACK: no exact title match for" << trackQuery;
                return;
            }
            const QUrl url = QUrl::fromLocalFile(meta.value("filePath").toString());
            QMetaObject::invokeMethod(&queueManager, "playNow",
                                      Q_ARG(QUrl, url),
                                      Q_ARG(QVariantMap, meta));
            qDebug() << "TEST-TRACK playNow:" << meta.value("title").toString()
                     << "| cover:" << meta.value("coverArtPath").toString();
        });
    }

    return app.exec();
}
