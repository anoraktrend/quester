// Desktop Linux system theme source: the freedesktop settings portal.
// org.freedesktop.portal.Settings exposes color-scheme (0 no preference,
// 1 prefer dark, 2 prefer light) and, on newer portals, accent-color as three
// doubles in 0..1; SettingChanged announces both. Without a portal (no
// session bus service) every function reports "unknown" and the app keeps
// today's always-dark look.
//
// Compiled for desktop Linux only (see CMakeLists.txt).

#include "systemtheme_platform.h"
#include "systemtheme_watcher.h"

#include <QColor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>

namespace
{

const char *kPortalService = "org.freedesktop.portal.Desktop";
const char *kPortalPath = "/org/freedesktop/portal/desktop";
const char *kPortalSettings = "org.freedesktop.portal.Settings";
const char *kAppearanceNs = "org.freedesktop.appearance";

bool portalAvailable()
{
    return QDBusConnection::sessionBus().interface()->isServiceRegistered(QLatin1String(kPortalService));
}

QVariant portalRead(const char *key)
{
    // Braces, not parentheses: the compiler reads the parenthesised form as a
    // function declaration (most vexing parse).
    QDBusInterface portal {QLatin1String(kPortalService), QLatin1String(kPortalPath),
                           QLatin1String(kPortalSettings)};
    if (!portal.isValid())
        return QVariant();
    const QDBusReply<QVariant> reply = portal.call(QStringLiteral("Read"), QLatin1String(kAppearanceNs),
                                                   QLatin1String(key));
    return reply.isValid() ? reply.value() : QVariant();
}

class PortalSchemeWatcher : public QuesterSchemeWatcher
{
public:
    PortalSchemeWatcher()
    {
        QDBusConnection::sessionBus().connect(QLatin1String(kPortalService), QLatin1String(kPortalPath),
                                              QLatin1String(kPortalSettings), QStringLiteral("SettingChanged"), this,
                                              SLOT(systemAppearanceMayHaveChanged()));
    }
};

} // namespace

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

bool questerPlatformAppearanceMayHaveChanged()
{
    // The change source here is an event, not a poll: every signal counts.
    return true;
}

bool questerPlatformColorSchemeDark(bool &dark)
{
    if (!portalAvailable())
        return false;
    const QVariant value = portalRead("color-scheme");
    if (!value.isValid())
        return false;
    const uint scheme = value.toUInt();
    if (scheme == 0) // the desktop expresses no preference
        return false;
    dark = scheme == 1;
    return true;
}

bool questerPlatformAccentColor(QColor &accent)
{
    if (!portalAvailable())
        return false;
    const QVariant value = portalRead("accent-color");
    const QVariantList rgb = value.toList();
    if (rgb.size() < 3)
        return false;
    accent = QColor::fromRgbF(rgb.at(0).toDouble(), rgb.at(1).toDouble(), rgb.at(2).toDouble());
    return accent.isValid();
}

void questerApplySystemPalette(bool, const QColor &)
{
    // The KDE platform theme already owns the application palette on Linux;
    // painting over it would fight the desktop instead of following it.
}

QuesterSchemeWatcher *questerPlatformSchemeWatcher()
{
    return portalAvailable() ? new PortalSchemeWatcher() : nullptr;
}
