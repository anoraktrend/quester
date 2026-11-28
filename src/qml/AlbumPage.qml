// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! The track list of one album.
Kirigami.ScrollablePage {
    id: root

    property string pageName: "album"

    required property PlaylistModel playlist
    required property AudioEngine engine
    property string artist
    property string album

    title: album.length > 0 ? album : i18n("Album")

    LibraryFilterProxyModel {
        id: albumProxy

        sourceModel: root.playlist
        artistFilter: root.artist
        albumFilter: root.album
    }

    ListView {
        id: trackList

        model: albumProxy
        reuseItems: true

        delegate: TrackDelegate {
            proxy: albumProxy
            engine: root.engine
            playlist: root.playlist
            width: ListView.view ? ListView.view.width : 0
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: trackList.count === 0
            icon.name: "media-album-track"
            text: i18n("This album is empty")
            explanation: i18n("The tracks may still be loading, or the album was removed from the library.")
        }
    }
}
