// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Artists grid view with drill-down to albums.
Kirigami.ScrollablePage {
    id: artistsView

    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow

    title: i18n("Artists")

    // Artist model - populated from playlist
    ListModel {
        id: artistModel
    }

    Component.onCompleted: {
        updateArtistModel()
    }

    Connections {
        target: artistsView.playlist
        function onModelReset() {
            updateArtistModel()
        }
        function onRowsInserted() {
            updateArtistModel()
        }
        function onRowsRemoved() {
            updateArtistModel()
        }
    }

    function updateArtistModel() {
        artistModel.clear()
        const artists = []
        const seenArtists = new Set()
        for (let i = 0; i < artistsView.playlist.count; i++) {
            const track = artistsView.playlist.get(i)
            if (!track.artist) continue;
            if (!seenArtists.has(track.artist)) {
                seenArtists.add(track.artist)
                artists.push({ "name": track.artist })
            }
        }
        artists.sort((a, b) => a.name.localeCompare(b.name))
        for (let i = 0; i < artists.length; i++) {
            artistModel.append(artists[i])
        }
    }

    GridView {
        id: artistGridView
        anchors.fill: parent
        anchors.margins: Kirigami.Units.mediumSpacing
        clip: true

        cellWidth: 180
        cellHeight: 220
        model: artistModel

        delegate: Item {
            width: artistGridView.cellWidth
            height: artistGridView.cellHeight

            property string artistName: model.name
            property string imageUrl: ""

            onArtistNameChanged: {
                imageUrl = ""
                if (artistsView.appWindow && artistsView.appWindow.fetchArtistImage) {
                    artistsView.appWindow.fetchArtistImage(artistName, function(artUrl) {
                        if (artUrl) imageUrl = artUrl;
                    });
                }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.mediumSpacing
                color: "transparent"

                Rectangle {
                    id: artistImageContainer
                    height: width
                    width: parent.width
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: Kirigami.Theme.viewBackgroundColor
                    radius: 5
                    border.width: imageUrl ? 2 : 0
                    border.color: Kirigami.Theme.highlightColor

                    Image {
                        anchors.fill: parent
                        anchors.margins: 2
                        source: imageUrl
                        fillMode: Image.PreserveAspectCrop
                    }

                    QQC2.Label {
                        anchors.centerIn: parent
                        width: parent.width - 10
                        text: model.name
                        color: Kirigami.Theme.textColor
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        visible: !imageUrl
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: artistsView.appWindow.showAlbumsForArtist(model.name)
                }
            }

            QQC2.Label {
                y: artistImageContainer.y + artistImageContainer.height + 5
                width: parent.width
                text: model.name
                font.bold: true
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                color: Kirigami.Theme.textColor
            }
        }
        ScrollBar.vertical: ScrollBar { }
    }
}