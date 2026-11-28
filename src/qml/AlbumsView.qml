// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Albums grid view - either all albums or filtered by artist.
Kirigami.ScrollablePage {
    id: albumsView

    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow
    property string artist: ""

    title: albumsView.artist.length > 0 ? albumsView.artist : i18n("Albums")

    // Filtered album model for artist-focused view
    ListModel {
        id: filteredAlbumModel
    }

    function filterAlbumsByArtist(artistName) {
        filteredAlbumModel.clear()
        for (let i = 0; i < albumsView.playlist.count; i++) {
            let album = albumsView.playlist.get(i)
            if (album.artist === artistName) {
                filteredAlbumModel.append(album)
            }
        }
    }

    function resetToArtistsView() {
        if (albumsView.appWindow) {
            albumsView.appWindow.showArtists()
        }
    }

    // Header for artist-focused view
    Rectangle {
        id: artistHeader
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 50
        color: Kirigami.Theme.alternateBackgroundColor
        visible: albumsView.artist.length > 0

        RowLayout {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.mediumSpacing
            spacing: Kirigami.Units.mediumSpacing

            QQC2.ToolButton {
                icon.name: "go-previous"
                onClicked: resetToArtistsView()
                QQC2.ToolTip.text: i18n("Return to artists view")
            }

            QQC2.Label {
                text: albumsView.artist
                color: Kirigami.Theme.textColor
                font.bold: true
                font.pixelSize: 16
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }
    }

    // Albums Grid View
    GridView {
        id: albumGridView
        anchors.top: artistHeader.visible ? artistHeader.bottom : parent.top
        anchors.topMargin: artistHeader.visible ? Kirigami.Units.mediumSpacing : 0
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.mediumSpacing
        clip: true

        cellWidth: 180
        cellHeight: 220
        model: albumsView.artist.length > 0 ? filteredAlbumModel : albumsView.playlist

        delegate: Item {
            width: albumGridView.cellWidth
            height: albumGridView.cellHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.mediumSpacing
                color: "transparent"

                Rectangle {
                    id: artContainer
                    height: width
                    width: parent.width
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: Kirigami.Theme.viewBackgroundColor
                    radius: 5
                    border.width: model.coverUrl ? 2 : 0
                    border.color: Kirigami.Theme.highlightColor

                    Image {
                        anchors.fill: parent
                        anchors.margins: 2
                        source: model.coverUrl
                        fillMode: Image.PreserveAspectCrop
                    }

                    QQC2.Label {
                        anchors.centerIn: parent
                        width: parent.width - 10
                        text: model.title || model.name
                        color: Kirigami.Theme.textColor
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        visible: !model.coverUrl
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: albumsView.appWindow.openAlbum(model.artist, model.album)
                    }
                }

                QQC2.Label {
                    y: artContainer.y + artContainer.height + 5
                    width: parent.width
                    text: model.title || model.name
                    font.bold: true
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.textColor
                }

                QQC2.Label {
                    y: artContainer.y + artContainer.height + 22
                    width: parent.width
                    text: model.artist
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.disabledTextColor
                }
            }
        }
        ScrollBar.vertical: ScrollBar { }
    }
}