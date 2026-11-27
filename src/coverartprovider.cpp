// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#include "coverartprovider.h"

#include "playlistmodel.h"

#include <QUrl>

CoverArtProvider::CoverArtProvider(PlaylistModel *model)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_model(model)
{
}

QImage CoverArtProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    QImage image;
    if (m_model) {
        const QString path = QUrl::fromPercentEncoding(id.toUtf8());
        image = m_model->coverFor(path);
    }
    if (!image.isNull() && requestedSize.isValid()
        && (requestedSize.width() < image.width() || requestedSize.height() < image.height())) {
        image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size) {
        *size = image.size();
    }
    return image;
}
