#include "systemtheme.h"

#include <QDebug>
#include <QGuiApplication>
#include <QPalette>

#include "systemtheme_platform.h"

SystemTheme::SystemTheme(QObject *parent)
    : QObject(parent)
{
#ifdef Q_OS_ANDROID
    // Only Android has a phone theme to follow (wallpaper + night mode).
    m_available = true;
    refresh();
#endif
}

void SystemTheme::refresh()
{
    if (!m_available)
        return;

    QColor seed;
    bool dark = m_dark;
    if (!questerPlatformTheme(seed, dark))
        return;
    if (seed == m_seed && dark == m_dark && m_scheme.background.isValid())
        return; // nothing changed (e.g. plain resume without wallpaper change)

    applyScheme(dark, seed);
}

void SystemTheme::applyScheme(bool dark, const QColor &seed)
{
    m_dark = dark;
    m_seed = seed;

    // Prefer the phone's own Material You palette (Android 12+ system colors);
    // only derive one from the wallpaper seed when the platform has none.
    MaterialScheme system;
    if (questerPlatformScheme(seed, dark, system)) {
        m_scheme = system;
    } else {
        m_scheme = materialSchemeFromSeed(seed, dark);
    }
    qInfo("quester: SystemTheme applied seed=#%06X dark=%d background=#%06X primary=#%06X card=#%06X",
          m_seed.rgb() & 0xFFFFFF, dark, m_scheme.background.rgb() & 0xFFFFFF,
          m_scheme.primary.rgb() & 0xFFFFFF, m_scheme.surfaceContainer.rgb() & 0xFFFFFF);

    // On non-Plasma platforms Kirigami.Theme (and the default Qt Quick
    // Controls style) read the application palette — set it so every
    // Kirigami-internal color follows the phone's theme too.
    QPalette pal;
    pal.setColor(QPalette::Window, m_scheme.background);
    pal.setColor(QPalette::WindowText, m_scheme.onBackground);
    pal.setColor(QPalette::Base, m_scheme.surface);
    pal.setColor(QPalette::AlternateBase, m_scheme.surfaceVariant);
    pal.setColor(QPalette::Text, m_scheme.onSurface);
    pal.setColor(QPalette::Button, m_scheme.surfaceVariant);
    pal.setColor(QPalette::ButtonText, m_scheme.onSurface);
    pal.setColor(QPalette::Highlight, m_scheme.primary);
    pal.setColor(QPalette::HighlightedText, m_scheme.onPrimary);
    pal.setColor(QPalette::ToolTipBase, m_scheme.surfaceVariant);
    pal.setColor(QPalette::ToolTipText, m_scheme.onSurface);
    if (auto *app = qApp)
        app->setPalette(pal);

    // Status/navigation bar tint + light/dark bar icons (Android only).
    questerApplySystemBars(m_scheme.surface, dark);

    emit paletteChanged();
}
