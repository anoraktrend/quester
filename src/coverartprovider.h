// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors
#pragma once

#include <QPointer>
#include <QQuickImageProvider>

class PlaylistModel;

//! QQuickImageProvider that serves embedded cover art to QML.
//!
//! Ids are percent-encoded local file paths; the provider looks the matching
//! track up in the playlist model and returns its embedded QImage, scaled
//! down to the requested size when one is given.
class CoverArtProvider : public QQuickImageProvider
{
public:
    explicit CoverArtProvider(PlaylistModel *model);

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    QPointer<PlaylistModel> m_model;
};
