// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Grid of album cards — every album, or the albums of one artist when the
//! shared albums model is restricted (see Main.openAlbumsForArtist).
Kirigami.ScrollablePage {
    id: root

    property string pageName: "albums"

    required property AlbumsModel albums
    property var appWindow

    title: albums && albums.artist.length > 0 ? albums.artist : i18n("Albums")

    GridView {
        id: albumGrid

        model: root.albums
        clip: true
        cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 10))))
        cellHeight: cellWidth + Kirigami.Units.gridUnit * 3.5

        delegate: QQC2.ItemDelegate {
            id: albumCard

            required property int index
            required property string name
            required property string artist
            required property int trackCount
            required property url coverUrl

            width: albumGrid.cellWidth
            height: albumGrid.cellHeight
            padding: Kirigami.Units.smallSpacing

            onClicked: root.appWindow.openAlbum(albumCard.artist, albumCard.name)

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: albumCard.width - Kirigami.Units.largeSpacing

                    Image {
                        id: albumCover

                        anchors.fill: parent
                        source: albumCard.coverUrl
                        visible: source.toString() !== "" && status !== Image.Error
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize: Qt.size(width * 2, height * 2)
                    }
                    Kirigami.Icon {
                        anchors.centerIn: parent
                        width: Kirigami.Units.iconSizes.large
                        height: Kirigami.Units.iconSizes.large
                        source: "media-album-track"
                        visible: !albumCover.visible
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: albumCard.name
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    font.weight: Font.DemiBold
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: albumCard.artist + " · " + i18np("1 track", "%1 tracks", albumCard.trackCount)
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.disabledTextColor
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: albumGrid.count === 0
            icon.name: "media-album-track"
            text: i18n("No albums yet")
            explanation: i18n("Albums appear here once your library has music.")
            helpfulAction: Kirigami.Action {
                text: i18n("Add Music Folder…")
                icon.name: "folder-open"
                onTriggered: root.appWindow.showAddFolderDialog()
            }
        }
    }
}
