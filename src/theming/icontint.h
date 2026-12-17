// Icon tinting policy: decide per icon whether our theme color may be painted
// over the artwork.
//
// QQuickIconImage applies icon.color as a CompositionMode_SourceIn fill over
// the whole alpha silhouette, so it is right for monochrome ("symbolic") art and
// wrong for a colorful or duotone desktop icon, which would collapse into a
// solid disc.  Which kind of art a name resolves to is a property of the
// artwork, not of the theme name: our bundled theme is monochrome and must be
// tinted (Qt does not recolor theme SVGs from the palette without a KDE platform
// theme - measured: a light and a dark application palette give identical
// pixels), while a colorful desktop theme must keep its own artwork.
//
// Chrome icon names are therefore chosen so that desktop themes answer with
// their own art: Oxygen, for example, keeps its symbolic set in
// X-KDE-OptionalDirectories, which a plain QIconLoader does not search, so a
// symbolic-only name such as view-media-track falls through Inherits=breeze and
// paints Breeze's monochrome #232629 art on a surface where it is invisible.
#ifndef ICONTINT_H
#define ICONTINT_H

#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>

/// True when every opaque pixel of @a img is (near) the same color, i.e. the
/// artwork is a mask that can safely be filled with one theme color.
bool questerIconArtIsMonochrome(const QImage &img);

/// QML-visible, cached decision for an icon name.
class IconTint : public QObject
{
    Q_OBJECT
public:
    explicit IconTint(QObject *parent = nullptr);

    /// True when `icon.color` may be set for @a name; false means the artwork
    /// carries its own colors and must be drawn untouched (set the color to
    /// transparent: alpha 0 makes QQuickIconImage skip the fill).
    Q_INVOKABLE bool tintsIcon(const QString &name);

private:
    QString m_theme;
    QHash<QString, bool> m_cache;
};

#endif // ICONTINT_H
