// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Grid of artist cards; clicking one opens its albums.
Kirigami.ScrollablePage {
    id: root

    property string pageName: "artists"

    required property ArtistsModel artists
    property var appWindow

    title: i18n("Artists")

    GridView {
        id: artistGrid

        model: root.artists
        clip: true
        cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 10))))
        cellHeight: cellWidth + Kirigami.Units.gridUnit * 3.5

        delegate: QQC2.ItemDelegate {
            id: artistCard

            required property int index
            required property string name
            required property int trackCount
            required property int albumCount
            required property url coverUrl

            width: artistGrid.cellWidth
            height: artistGrid.cellHeight
            padding: Kirigami.Units.smallSpacing

            onClicked: root.appWindow.openAlbumsForArtist(artistCard.name)

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: artistCard.width - Kirigami.Units.largeSpacing

                    Image {
                        id: artistCover

                        anchors.fill: parent
                        source: artistCard.coverUrl
                        visible: source.toString() !== "" && status !== Image.Error
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize: Qt.size(width * 2, height * 2)
                    }
                    Kirigami.Icon {
                        anchors.centerIn: parent
                        width: Kirigami.Units.iconSizes.large
                        height: Kirigami.Units.iconSizes.large
                        source: "view-media-artist"
                        visible: !artistCover.visible
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: artistCard.name
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    font.weight: Font.DemiBold
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: i18np("1 album", "%1 albums", artistCard.albumCount)
                          + " · " + i18np("1 track", "%1 tracks", artistCard.trackCount)
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.disabledTextColor
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: artistGrid.count === 0
            icon.name: "view-media-artist"
            text: i18n("No artists yet")
            explanation: i18n("Artists appear here once your library has music.")
            helpfulAction: Kirigami.Action {
                text: i18n("Add Music Folder…")
                icon.name: "folder-open"
                onTriggered: root.appWindow.showAddFolderDialog()
            }
        }
    }
}
