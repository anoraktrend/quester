#include "icontint.h"

#include <QColor>
#include <QIcon>
#include <QLoggingCategory>
#include <QSize>

Q_LOGGING_CATEGORY(icontint, "quester.icontint", QtCriticalMsg)

bool questerIconArtIsMonochrome(const QImage &img)
{
    if (img.isNull())
        return true; // nothing to preserve

    const QImage image = img.convertToFormat(QImage::Format_ARGB32);
    // Only fully opaque pixels count: anti-aliased edges blend towards the
    // background and would look like extra colors.
    int count = 0;
    qreal r = 0, g = 0, b = 0;
    QVector<QRgb> inks;
    inks.reserve(image.width() * image.height() / 4);
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) < 128)
                continue;
            const QColor c(line[x]);
            r += c.redF();
            g += c.greenF();
            b += c.blueF();
            inks.append(line[x]);
            ++count;
        }
    }
    if (count == 0)
        return true;

    r /= count;
    g /= count;
    b /= count;

    // A duotone or colorful icon has pixels far from its mean; a symbolic one has
    // a single ink color plus a little anti-aliasing.
    static const qreal kMaxDeviation = 0.12; // ~31/255 per channel
    for (QRgb px : inks) {
        const QColor c(px);
        const qreal dev = qMax(qAbs(c.redF() - r), qMax(qAbs(c.greenF() - g), qAbs(c.blueF() - b)));
        if (dev > kMaxDeviation)
            return false;
    }
    return true;
}

IconTint::IconTint(QObject *parent)
    : QObject(parent)
{
}

bool IconTint::tintsIcon(const QString &name)
{
    const QString theme = QIcon::themeName();
    if (theme != m_theme) { // the answer belongs to one theme
        m_theme = theme;
        m_cache.clear();
    }
    const auto found = m_cache.constFind(name);
    if (found != m_cache.constEnd())
        return *found;

    const QImage art = QIcon::fromTheme(name).pixmap(QSize(22, 22)).toImage();
    const bool tint = questerIconArtIsMonochrome(art);
    m_cache.insert(name, tint);
    qCDebug(icontint) << name << "theme" << theme << "monochrome art:" << tint;
    return tint;
}
