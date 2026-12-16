#pragma once

#include <QColor>
#include <QObject>

#include "materialpalette.h"

class QuesterSchemeWatcher;

// QML singleton `SystemTheme` (net.helltop.quester 1.0).
//
// On Android it follows the phone's theme: Material You colors derived from
// the wallpaper plus the system light/dark mode, and it also sets the
// application palette so Kirigami.Theme follows. On desktop it follows the
// system light/dark preference and accent color (PureDarwin global
// preferences, the Linux settings portal) through `colorSchemeDark` /
// `systemAccentColor`, live where the platform announces changes; `available`
// stays false there so QML keeps its own palette properties.
class SystemTheme : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool dark READ dark NOTIFY paletteChanged)
    Q_PROPERTY(QColor seedColor READ seedColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor viewBackgroundColor READ viewBackgroundColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor cardBackgroundColor READ cardBackgroundColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor alternateBackgroundColor READ alternateBackgroundColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor highlightColor READ highlightColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor highlightedTextColor READ highlightedTextColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor buttonBackgroundColor READ buttonBackgroundColor NOTIFY paletteChanged)
    // Desktop light/dark: known+value from the platform, and the accent the
    // desktop draws selection with. Unknown platforms report known == false
    // and QML keeps its historical dark fallbacks.
    Q_PROPERTY(bool colorSchemeKnown READ colorSchemeKnown NOTIFY schemeChanged)
    Q_PROPERTY(bool colorSchemeDark READ colorSchemeDark NOTIFY schemeChanged)
    Q_PROPERTY(bool hasSystemAccent READ hasSystemAccent NOTIFY schemeChanged)
    Q_PROPERTY(QColor systemAccentColor READ systemAccentColor NOTIFY schemeChanged)

public:
    explicit SystemTheme(QObject *parent = nullptr);

    bool available() const { return m_available; }
    bool dark() const { return m_dark; }
    QColor seedColor() const { return m_seed; }
    QColor backgroundColor() const { return m_scheme.background; }
    QColor viewBackgroundColor() const { return m_scheme.surface; }
    QColor cardBackgroundColor() const { return m_scheme.surfaceContainer; }
    QColor alternateBackgroundColor() const { return m_scheme.surfaceVariant; }
    QColor highlightColor() const { return m_scheme.primary; }
    QColor textColor() const { return m_scheme.onSurface; }
    QColor highlightedTextColor() const { return m_scheme.onPrimary; }
    QColor buttonBackgroundColor() const { return m_scheme.primaryContainer; }
    bool colorSchemeKnown() const { return m_schemeKnown; }
    bool colorSchemeDark() const { return m_schemeDark; }
    bool hasSystemAccent() const { return m_accentKnown; }
    QColor systemAccentColor() const { return m_accent; }

    // Re-read the system theme (wallpaper colors, night mode). Cheap; call on
    // app resume or on demand. Emits paletteChanged only when it changed.
    Q_INVOKABLE void refresh();

signals:
    void paletteChanged();
    void schemeChanged();

private:
    void applyScheme(bool dark, const QColor &seed);
    void refreshScheme();

    bool m_available = false;
    bool m_dark = true;
    QColor m_seed;
    MaterialScheme m_scheme;
    bool m_schemeKnown = false;
    bool m_schemeDark = true;
    bool m_accentKnown = false;
    QColor m_accent;
    QuesterSchemeWatcher *m_watcher = nullptr;
};
