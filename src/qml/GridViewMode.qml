// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Grid view mode with artists/albums drill-down (Quester 1 style).
GridViewMode {
    id: gridViewMode

    property string viewMode: "artists" // "artists" or "albums"
    property string currentArtist: ""
    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow
    property bool selectionMode: false
    property var selectedAlbums: []
    property real fontScale: 1.0

    anchors.fill: parent

    // Filtered album model for artist-focused view
    ListModel {
        id: filteredAlbumModel
    }

    // Artist model - populated from playlist
    ListModel {
        id: artistModel
    }

    Component.onCompleted: {
        updateArtistModel()
    }

    Connections {
        target: gridViewMode.playlist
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
        for (let i = 0; i < gridViewMode.playlist.count; i++) {
            const album = gridViewMode.playlist.get(i)
            if (!album.artist) continue;
            if (!seenArtists.has(album.artist)) {
                seenArtists.add(album.artist)
                artists.push({ "name": album.artist })
            }
        }
        artists.sort((a, b) => a.name.localeCompare(b.name))
        for (let i = 0; i < artists.length; i++) {
            artistModel.append(artists[i])
        }
    }

    function filterAlbumsByArtist(artistName) {
        filteredAlbumModel.clear()
        for (let i = 0; i < gridViewMode.playlist.count; i++) {
            let album = gridViewMode.playlist.get(i)
            if (album.artist === artistName) {
                filteredAlbumModel.append(album)
            }
        }
    }

    function resetToArtistsView() {
        viewMode = "artists"
        currentArtist = ""
    }

    function loadArtistAlbums(artistName) {
        filterAlbumsByArtist(artistName)
        currentArtist = artistName
        viewMode = "albums"
    }

    // Header for artist-focused view
    Rectangle {
        id: artistHeader
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 50
        color: Kirigami.Theme.alternateBackgroundColor
        visible: gridViewMode.viewMode === "albums" && gridViewMode.currentArtist !== ""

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
                text: gridViewMode.currentArtist
                color: Kirigami.Theme.textColor
                font.bold: true
                font.pixelSize: 16
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }
    }

    // Artists Grid View
    GridView {
        id: artistGridView
        anchors.top: artistHeader.visible ? artistHeader.bottom : parent.top
        anchors.topMargin: artistHeader.visible ? Kirigami.Units.mediumSpacing : 0
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.mediumSpacing
        clip: true
        visible: gridViewMode.viewMode === "artists"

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
                if (gridViewMode.appWindow && gridViewMode.appWindow.fetchArtistImage) {
                    gridViewMode.appWindow.fetchArtistImage(artistName, function(artUrl) {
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
                    onClicked: gridViewMode.loadArtistAlbums(model.name)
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
        visible: gridViewMode.viewMode === "albums"

        cellWidth: 180
        cellHeight: 220
        model: gridViewMode.updatingArtist ? null : (gridViewMode.currentArtist ? filteredAlbumModel : gridViewMode.playlist)

        delegate: Item {
            width: albumGridView.cellWidth
            height: albumGridView.cellHeight

            QQC2.CheckBox {
                visible: gridViewMode.selectionMode
                anchors.top: parent.top
                anchors.left: parent.left
                checked: gridViewMode.selectedAlbums.indexOf(model.mbid || model.path) !== -1
                onCheckedChanged: {
                    if (checked && gridViewMode.selectedAlbums.indexOf(model.mbid || model.path) === -1) {
                        gridViewMode.selectedAlbums.push(model.mbid || model.path);
                    } else if (!checked) {
                        const idx = gridViewMode.selectedAlbums.indexOf(model.mbid || model.path);
                        if (idx !== -1) gridViewMode.selectedAlbums.splice(idx, 1);
                    }
                }
            }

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
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) {
                                if (gridViewMode.selectedAlbums.length > 0) {
                                    selectionMenu.popup()
                                } else {
                                    gridContextMenu.popup()
                                }
                            } else {
                                if (gridViewMode.selectionMode) {
                                    const idx = gridViewMode.selectedAlbums.indexOf(model.mbid || model.path);
                                    if (idx === -1) gridViewMode.selectedAlbums.push(model.mbid || model.path);
                                    else gridViewMode.selectedAlbums.splice(idx, 1);
                                } else {
                                    gridViewMode.engine.play(model.sourceIndex);
                                }
                            }
                        }

                        Menu {
                            id: gridContextMenu
                            QQC2.MenuItem {
                                text: i18n("Play Album")
                                onTriggered: gridViewMode.appWindow.playAlbum(model.artist, model.album)
                            }
                            QQC2.MenuItem {
                                text: i18n("Add to Queue")
                                onTriggered: gridViewMode.appWindow.addAlbumToQueue(model.artist, model.album)
                            }
                        }
                    }
                }

                Menu {
                    id: selectionMenu
                    QQC2.MenuItem {
                        text: i18n("Add selected to queue")
                        onTriggered: {
                            gridViewMode.appWindow.addAlbumsToQueue(gridViewMode.selectedAlbums);
                            gridViewMode.selectedAlbums = [];
                            gridViewMode.selectionMode = false;
                        }
                    }
                    QQC2.MenuItem {
                        text: i18n("Play selected")
                        onTriggered: {
                            gridViewMode.appWindow.playAlbums(gridViewMode.selectedAlbums);
                            gridViewMode.selectedAlbums = [];
                            gridViewMode.selectionMode = false;
                        }
                    }
                    QQC2.MenuItem {
                        text: i18n("Clear selection")
                        onTriggered: {
                            gridViewMode.selectedAlbums = [];
                        }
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
                    font.pixelSize: 12 * gridViewMode.fontScale
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.textColor
                }
            }
        }
        ScrollBar.vertical: ScrollBar { }
    }
}