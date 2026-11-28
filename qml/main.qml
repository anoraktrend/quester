import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import Quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: window

    property real fontScale: Math.max(0.8, Math.min(width, height) / 600)
    property string lastfmAuthToken
    property bool selectionMode: false
    property var selectedAlbums: []
    property color themeBackgroundColor: Kirigami.Theme.backgroundColor || "#1a1a1a"
    property color themeViewBackgroundColor: Kirigami.Theme.viewBackgroundColor || "#2a2a2a"
    property color themeAlternateBackgroundColor: Kirigami.Theme.alternateBackgroundColor || "#333333"
    property color themeHighlightColor: Kirigami.Theme.highlightColor || "#0078d4"
    property color themeTextColor: Kirigami.Theme.textColor || "#ffffff"
    property color themeHighlightedTextColor: Kirigami.Theme.highlightedTextColor || "#ffffff"
    property color themeButtonBackgroundColor: Kirigami.Theme.buttonBackgroundColor || "#404040"

    function formatDuration(ms) {
        var secs = Math.floor(ms / 1000)
        var mins = Math.floor(secs / 60)
        var hours = Math.floor(mins / 60)
        var days = Math.floor(hours / 24)

        if (days > 0) return days + "d " + (hours % 24) + "h"
        if (hours > 0) return hours + "h " + (mins % 60) + "m"
        if (mins > 0) return mins + "m " + (secs % 60) + "s"
        return secs + "s"
    }

    width: 800
    height: 600
    visible: !startMinimized
    color: themeBackgroundColor
    visibility: startFullscreen ? Kirigami.ApplicationWindow.FullScreen : (startMinimized ? Kirigami.ApplicationWindow.Minimized : Kirigami.ApplicationWindow.Windowed)

    // === NEW BACKEND MODELS ===
    QTrackModel {
        id: trackModel
        Component.onCompleted: trackModel.setDatabase(libraryDatabase)
    }

    QAlbumModel {
        id: albumModel
        Component.onCompleted: albumModel.setDatabase(libraryDatabase)
    }

    QArtistModel {
        id: artistModel
        Component.onCompleted: artistModel.setDatabase(libraryDatabase)
    }

    QQueueModel {
        id: qQueueModel
        Component.onCompleted: qQueueModel.setQueueManager(queueManager)
    }

    QPlaylistModel {
        id: qPlaylistModel
        Component.onCompleted: qPlaylistModel.setDatabase(libraryDatabase)
    }

    QFileBrowserModel {
        id: fileBrowserModel
    }

    // === BACKEND CONNECTIONS ===
    Connections {
        target: libraryScanner
        onScanProgress: {
            scanProgressBar.value = current
            scanProgressBar.maximumValue = total
            scanStatusLabel.text = qsTr("Scanning: %1").arg(currentFile)
        }
        onScanCompleted: {
            scanProgressBar.visible = false
            scanStatusLabel.text = qsTr("Scan complete: %1 files").arg(result.filesFound)
            artistModel.refresh()
            albumModel.refresh()
            trackModel.refresh()
        }
        onFileAdded: {
            artistModel.refresh()
            albumModel.refresh()
        }
        onFileRemoved: {
            artistModel.refresh()
            albumModel.refresh()
        }
    }

    Connections {
        target: mediaPlayerManager
        onStateChanged: {
            // Update play/pause button
        }
        onCurrentMetadataChanged: {
            nowPlayingTitle.text = mediaPlayerManager.currentMetadata.title || ""
            nowPlayingArtist.text = mediaPlayerManager.currentMetadata.artist || ""
        }
        onErrorOccurred: {
            console.error("Playback error:", error)
        }
    }

    Connections {
        target: queueManager
        onQueueChanged: {
            qQueueModel.onQueueChanged()
        }
        onCurrentIndexChanged: {
            qQueueModel.onCurrentIndexChanged()
        }
    }

    // === DIALOGS ===
    Dialog {
        id: removePlaylistDialog
        property string playlistName
        title: qsTr("Remove Playlist")
        standardButtons: Dialog.Ok | Dialog.Cancel
        modal: true
        onAccepted: playlistManager.deletePlaylist(playlistName)
        Label {
            text: qsTr("Are you sure you want to remove the playlist '%1'?").arg(removePlaylistDialog.playlistName)
        }
    }

    Dialog {
        id: savePlaylistDialog
        title: qsTr("Save Queue as Playlist")
        standardButtons: Dialog.Save | Dialog.Cancel
        modal: true
        onAccepted: {
            playlistManager.createPlaylist(playlistNameField.text)
            // Add current queue tracks to playlist
            var tracks = []
            for (var i = 0; i < qQueueModel.count; i++) {
                var item = qQueueModel.get(i)
                tracks.push(item)
            }
        }
        ColumnLayout {
            Label { text: qsTr("Playlist Name:") }
            TextField { id: playlistNameField }
        }
    }

    Dialog {
        id: lbPlaylistDialog
        title: qsTr("Save Queue to ListenBrainz")
        standardButtons: Dialog.Ok | Dialog.Cancel
        modal: true
        onAccepted: {
            var tracks = []
            for (var i = 0; i < qQueueModel.count; i++) {
                var item = qQueueModel.get(i)
                tracks.push({
                    "title": item.title,
                    "artist": item.artist,
                    "album": item.album
                })
            }
        }
        ColumnLayout {
            Label { text: qsTr("Playlist Name:") }
            TextField { id: lbPlaylistNameField }
        }
    }

    // ListenBrainz playlists
    ListModel { id: lbPlaylistsModel }
    Connections {
        target: statistics
        function onPlaylistsLoaded(playlists) {
            lbPlaylistsModel.clear()
            for (var i = 0; i < playlists.length; i++) lbPlaylistsModel.append(playlists[i])
        }
    }

    Dialog {
        id: lbPlaylistsViewDialog
        title: qsTr("ListenBrainz Playlists")
        anchors.centerIn: parent
        width: Math.min(500, parent.width - 40)
        height: Math.min(400, parent.height - 40)
        modal: true
        standardButtons: Dialog.Close
        ListView {
            id: lbPlaylistsListView
            anchors.fill: parent
            model: lbPlaylistsModel
            delegate: Rectangle {
                width: ListView.view.width
                height: 60
                color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor
                Column {
                    anchors.centerIn: parent
                    Text { text: model.name; font.bold: true; color: themeTextColor }
                    Text { text: model.creator + " - " + model.track_count + " tracks"; font.pixelSize: 12; color: themeTextColor }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: Qt.openUrlExternally(model.url)
                }
            }
        }
    }

    // JSPF Playlist dialog
    Dialog {
        id: jspfPlaylistDialog
        property string currentIdentifier: ""
        title: qsTr("JSPF Playlist")
        anchors.centerIn: parent
        width: Math.min(600, parent.width - 40)
        height: Math.min(500, parent.height - 40)
        modal: true
        standardButtons: Dialog.Close
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label { id: jspfPlaylistTitle; text: qsTr("Playlist"); font.bold: true; font.pixelSize: 16; color: themeTextColor; Layout.fillWidth: true }
                Button { text: qsTr("Save to Cache"); onClicked: mpdClient.saveJspfPlaylistToCache(jspfPlaylistDialog.currentIdentifier) }
            }
            Label { id: jspfPlaylistCreator; text: qsTr("by Unknown"); color: themeTextColor; font.pixelSize: 12 }
            ListView {
                id: jspfTrackListView
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: mpdClient.playlistTrackModel
                delegate: Rectangle {
                    width: ListView.view.width
                    height: 40
                    color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 10
                        Text { text: model.title; color: themeTextColor; font.pixelSize: 14; Layout.fillWidth: true; elide: Text.ElideRight }
                        Text { text: model.creator; color: themeTextColor; font.pixelSize: 12; Layout.preferredWidth: 100; elide: Text.ElideRight }
                        Text { text: model.duration; color: themeTextColor; font.pixelSize: 12 }
                    }
                }
                ScrollBar.vertical: ScrollBar {}
            }
        }
    }

    // === SCAN PROGRESS BAR ===
    ProgressBar {
        id: scanProgressBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 3
        visible: false
        indeterminate: true
    }
    Label {
        id: scanStatusLabel
        anchors.top: scanProgressBar.bottom
        anchors.left: parent.left
        anchors.leftMargin: 10
        font.pixelSize: 12
        color: themeHighlightColor
        visible: scanProgressBar.visible
    }

    // === GLOBAL DRAWER ===
    globalDrawer: Kirigami.GlobalDrawer {
        isMenu: true
        actions: [
            Kirigami.Action { icon.name: "view-refresh"; text: qsTr("Refresh Library"); onTriggered: libraryScanner.rescanAll() },
            Kirigami.Action { icon.name: "document-open-folder"; text: qsTr("Library"); onTriggered: coverFlow.state = "libraryView" },
            Kirigami.Action { icon.name: "view-media-playlist"; text: qsTr("Queue"); onTriggered: coverFlow.state = "queueView" },
            Kirigami.Action { icon.name: "playlist-editor"; text: qsTr("Playlists"); onTriggered: coverFlow.state = "playlistsView" },
            Kirigami.Action { icon.name: "applications-multimedia"; text: qsTr("Visualizer"); onTriggered: coverFlow.state = "visualizerView" },
            Kirigami.Action { icon.name: "view-statistics"; text: qsTr("Wrapped"); onTriggered: coverFlow.state = "wrappedView" },
            Kirigami.Action { icon.name: "configure"; text: qsTr("Settings"); onTriggered: settingsWindow.show() }
        ]
    }

    pageStack.initialPage: Kirigami.Page {
        property alias coverFlow: coverFlow

        function goToVisualizer() {
            coverFlow.state = "visualizerView"
        }

        title: qsTr("Quester")
        Component.onCompleted: {
            // Start library scan
            libraryScanner.scanDirectories(settings.value("library/watchDirectories", [defaultMusicDir]))
        }
        actions: [
            Kirigami.Action { text: qsTr("Flow View"); icon.name: "view-coverflow"; visible: coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "flow"; onTriggered: coverFlow.viewMode = "flow" },
            Kirigami.Action { text: qsTr("Grid View"); icon.name: "view-list-icons"; visible: coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "grid"; onTriggered: coverFlow.viewMode = "grid" },
            Kirigami.Action { text: qsTr("Artists View"); icon.name: "view-media-artist"; visible: coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "artists"; onTriggered: coverFlow.viewMode = "artists" },
            Kirigami.Action { text: qsTr("File Browser"); icon.name: "folder"; visible: coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "browser"; onTriggered: coverFlow.viewMode = "browser" }
        ]

        footer: Item {
            id: bottomControls
            height: 100
            z: 20

            Item {
                id: standardControls
                anchors.fill: parent
                visible: coverFlow.state !== "visualizerView"

                Rectangle {
                    anchors.fill: parent
                    color: themeBackgroundColor
                }

                Slider {
                    id: progressBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    hoverEnabled: true
                    from: 0
                    to: mediaPlayerManager.duration > 0 ? mediaPlayerManager.duration : 1
                    onMoved: mediaPlayerManager.seek(value)

                    Rectangle {
                        parent: progressBar.background
                        width: progressBar.visualPosition * parent.width
                        height: parent.height
                        radius: 3
                        color: themeHighlightColor
                    }

                    Binding on value {
                        when: !progressBar.pressed
                        value: mediaPlayerManager.position
                    }

                    background: Rectangle {
                        x: progressBar.leftPadding
                        y: progressBar.topPadding + progressBar.availableHeight / 2 - height / 2
                        implicitWidth: 200
                        implicitHeight: 6
                        width: progressBar.availableWidth
                        height: implicitHeight
                        color: Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.2)
                        radius: 3
                    }

                    handle: Rectangle {
                        x: progressBar.leftPadding + progressBar.visualPosition * (progressBar.availableWidth - width)
                        y: progressBar.topPadding + progressBar.availableHeight / 2 - height / 2
                        implicitWidth: 16
                        implicitHeight: 16
                        radius: 8
                        color: themeHighlightColor
                        border.color: Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.2)
                        border.width: 1
                        visible: progressBar.pressed || progressBar.hovered
                    }
                }

                RowLayout {
                    anchors.top: progressBar.bottom
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 20

                    Rectangle {
                        Layout.preferredHeight: 64
                        Layout.preferredWidth: 64
                        color: themeViewBackgroundColor
                        visible: coverFlow.state === "libraryView"
                        radius: 4
                        clip: true
                        Image { anchors.fill: parent; source: coverFlow.currentAlbumArt; fillMode: Image.PreserveAspectCrop }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: nowPlayingTitle; font.pixelSize: 18 * fontScale; font.bold: true; color: themeTextColor; Layout.fillWidth: true; elide: Text.ElideRight }
                        Text { text: nowPlayingArtist; font.pixelSize: 14 * fontScale; color: themeTextColor; Layout.fillWidth: true; elide: Text.ElideRight }
                    }

                    RowLayout { spacing: 15
                        Button { icon.name: "media-playlist-shuffle"; icon.color: queueManager.shuffle ? themeHighlightColor : themeTextColor; flat: true; onClicked: queueManager.setShuffle(!queueManager.shuffle); ToolTip.visible: hovered; ToolTip.text: qsTr("Shuffle") }
                        Button { icon.name: "media-skip-backward"; icon.width: 22 * fontScale; icon.height: 22 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.previous(); flat: true; ToolTip.visible: hovered; ToolTip.text: qsTr("Previous") }
                        Button { icon.name: mediaPlayerManager.state === 1 ? "media-playback-pause" : "media-playback-start"; icon.width: 24 * fontScale; icon.height: 24 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.state === 1 ? mediaPlayerManager.pause() : mediaPlayerManager.play(); flat: false; ToolTip.visible: hovered; ToolTip.text: qsTr("Play/Pause") }
                        Button { icon.name: "media-skip-forward"; icon.width: 22 * fontScale; icon.height: 22 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.next(); flat: true; ToolTip.visible: hovered; ToolTip.text: qsTr("Next") }
                        Button {
                            property int mode: queueManager.loopMode
                            icon.name: mode === 1 ? "media-playlist-repeat" : (mode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat")
                            icon.color: mode === 0 ? themeTextColor : themeHighlightColor
                            icon.width: 20 * fontScale
                            icon.height: 20 * fontScale
                            opacity: mode === 0 ? 0.6 : 1
                            flat: true
                            onClicked: {
                                if (mode === 0) queueManager.setLoopMode(1)
                                else if (mode === 1) queueManager.setLoopMode(2)
                                else queueManager.setLoopMode(0)
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: mode === 0 ? qsTr("Repeat: Off") : (mode === 1 ? qsTr("Repeat: All") : qsTr("Repeat: One"))
                        }
                    }
                }
            }

            Item {
                id: visualizerControls
                anchors.fill: parent
                visible: coverFlow.state === "visualizerView"

                Rectangle { anchors.fill: parent; color: themeBackgroundColor }

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 20
                    spacing: 2
                    Text { text: nowPlayingTitle; font.pixelSize: 16 * fontScale; font.bold: true; color: themeTextColor; Layout.maximumWidth: 300; elide: Text.ElideRight }
                    Text { text: nowPlayingArtist; font.pixelSize: 12 * fontScale; color: themeTextColor; Layout.maximumWidth: 300; elide: Text.ElideRight }
                }

                RowLayout {
                    anchors.centerIn: parent
                    spacing: 30
                    Button { icon.name: "media-skip-backward"; icon.width: 32 * fontScale; icon.height: 32 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.previous(); ToolTip.visible: hovered; ToolTip.text: qsTr("Previous") }
                    Button { icon.name: mediaPlayerManager.state === 1 ? "media-playback-pause" : "media-playback-start"; icon.width: 48 * fontScale; icon.height: 48 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.state === 1 ? mediaPlayerManager.pause() : mediaPlayerManager.play(); ToolTip.visible: hovered; ToolTip.text: qsTr("Play/Pause") }
                    Button { icon.name: "media-skip-forward"; icon.width: 32 * fontScale; icon.height: 32 * fontScale; icon.color: themeTextColor; onClicked: mediaPlayerManager.next(); ToolTip.visible: hovered; ToolTip.text: qsTr("Next") }
                }

                Button {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 20
                    text: qsTr("Back")
                    icon.name: "go-previous"
                    icon.color: themeTextColor
                    onClicked: coverFlow.state = "libraryView"
                }
            }
        }

        Item {
            id: coverFlow
            property string viewMode: "flow"
            property string currentAlbumArt: ""

            anchors.fill: parent
            state: {
                if (startView === "visualizer") return "visualizerView"
                if (startView === "queue") return "queueView"
                if (startView === "playlists") return "playlistsView"
                if (startView === "wrapped") return "wrappedView"
                return "libraryView"
            }
            states: [
                State {
                    name: "libraryView"
                    PropertyChanges { target: pathView; opacity: 1 }
                    PropertyChanges { target: pathViewScale; xScale: 1; yScale: 1 }
                    PropertyChanges { target: visualizerView; opacity: 0; visible: false }
                    PropertyChanges { target: gradientRect; opacity: 1 }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: artistGridView; opacity: 0; visible: false }
                    PropertyChanges { target: albumGridView; opacity: 0; visible: false }
                    PropertyChanges { target: fileBrowserView; opacity: 0; visible: false }
                },
                State {
                    name: "visualizerView"
                    PropertyChanges { target: pathView; opacity: 0 }
                    PropertyChanges { target: pathViewScale; xScale: 5; yScale: 5 }
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: gradientRect; opacity: 0 }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: artistGridView; opacity: 0; visible: false }
                    PropertyChanges { target: albumGridView; opacity: 0; visible: false }
                    PropertyChanges { target: fileBrowserView; opacity: 0; visible: false }
                },
                State {
                    name: "queueView"
                    PropertyChanges { target: pathView; opacity: 0 }
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: queueListView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: artistGridView; opacity: 0; visible: false }
                    PropertyChanges { target: albumGridView; opacity: 0; visible: false }
                    PropertyChanges { target: fileBrowserView; opacity: 0; visible: false }
                },
                State {
                    name: "playlistsView"
                    PropertyChanges { target: pathView; opacity: 0 }
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: playlistListView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: artistGridView; opacity: 0; visible: false }
                    PropertyChanges { target: albumGridView; opacity: 0; visible: false }
                    PropertyChanges { target: fileBrowserView; opacity: 0; visible: false }
                },
                State {
                    name: "wrappedView"
                    PropertyChanges { target: pathView; opacity: 0 }
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: true }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: artistGridView; opacity: 0; visible: false }
                    PropertyChanges { target: albumGridView; opacity: 0; visible: false }
                    PropertyChanges { target: fileBrowserView; opacity: 0; visible: false }
                }
            ]

            // === FLOW VIEW (COVER FLOW) ===
            PathView {
                id: pathView
                visible: coverFlow.viewMode === "flow" && coverFlow.state === "libraryView"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 320
                z: 2
                model: albumModel
                pathItemCount: { var c = Math.floor(width / 140); return Math.max(5, c % 2 === 0 ? c + 1 : c); }
                preferredHighlightBegin: 0.5
                preferredHighlightEnd: 0.5
                highlightRangeMode: PathView.StrictlyEnforceRange

                transform: Scale {
                    id: pathViewScale
                    origin.x: pathView.width / 2
                    origin.y: pathView.height / 2
                    xScale: 1
                    yScale: 1
                }

                delegate: Item {
                    width: 200
                    height: 200
                    visible: coverFlow.viewMode === "flow"
                    scale: PathView.iconScale !== undefined ? PathView.iconScale : 1
                    opacity: PathView.iconOpacity !== undefined ? PathView.iconOpacity : 1
                    z: PathView.z !== undefined ? PathView.z : 0

                    Rectangle {
                        id: albumCover
                        anchors.fill: parent
                        color: themeViewBackgroundColor
                        radius: 5
                        border.width: model.coverArtPath ? 2 : 0
                        border.color: themeHighlightColor
                        clip: true
                        Image {
                            anchors.fill: parent
                            anchors.margins: 2
                            source: model.coverArtPath || ""
                            fillMode: Image.PreserveAspectCrop
                        }
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 10
                            text: model.name
                            color: themeTextColor
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                            visible: !model.coverArtPath
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                contextMenu.popup()
                            } else {
                                queueManager.addToQueue(Qt.resolvedUrl("file://" + model.filePath), {
                                    title: model.name,
                                    artist: model.artist,
                                    album: model.name,
                                    coverArtPath: model.coverArtPath,
                                    trackId: model.trackId
                                })
                                coverFlow.state = "queueView"
                            }
                        }
                        Menu {
                            id: contextMenu
                            MenuItem { 
                                text: qsTr("Play Album"); 
                                onTriggered: { 
                                    mediaPlayerManager.setSource(Qt.resolvedUrl("file://" + model.filePath))
                                    mediaPlayerManager.play() 
                                } 
                            }
                            MenuItem { 
                                text: qsTr("Add to Queue"); 
                                onTriggered: { 
                                    queueManager.addToQueue(Qt.resolvedUrl("file://" + model.filePath), { 
                                        title: model.name, 
                                        artist: model.artist, 
                                        album: model.name, 
                                        coverArtPath: model.coverArtPath, 
                                        trackId: model.trackId 
                                    }) 
                                } 
                            }
                            MenuItem { 
                                text: qsTr("View Artist"); 
                                onTriggered: { 
                                    coverFlow.viewMode = "artists"; 
                                    artistModel.refresh() 
                                } 
                            }
                        }
                    }
                }

                path: Path {
                    startX: 0; startY: 125
                    PathAttribute { name: "iconScale"; value: 0.5 }
                    PathAttribute { name: "iconOpacity"; value: 0.6 }
                    PathAttribute { name: "z"; value: 0 }
                    PathLine { x: coverFlow.width * 0.5; y: 125 }
                    PathAttribute { name: "iconScale"; value: 1.2 }
                    PathAttribute { name: "iconOpacity"; value: 1 }
                    PathAttribute { name: "z"; value: 100 }
                    PathLine { x: coverFlow.width; y: 125 }
                    PathAttribute { name: "iconScale"; value: 0.5 }
                    PathAttribute { name: "iconOpacity"; value: 0.6 }
                    PathAttribute { name: "z"; value: 0 }
                }
            }

            // === ARTIST GRID VIEW ===
            GridView {
                id: artistGridView
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Kirigami.Units.mediumSpacing
                clip: true
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "artists"
                cellWidth: 180
                cellHeight: 220
                model: artistModel

                delegate: Item {
                    width: artistGridView.cellWidth
                    height: artistGridView.cellHeight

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
                            color: themeViewBackgroundColor
                            radius: 5
                            border.width: model.coverArtPath ? 2 : 0
                            border.color: themeHighlightColor
                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: model.coverArtPath
                                fillMode: Image.PreserveAspectCrop
                            }
                        }
                        Text {
                            y: artistImageContainer.y + artistImageContainer.height + 5
                            width: parent.width
                            text: model.name
                            font.bold: true
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            coverFlow.viewMode = "grid"
                            albumModel.setArtistFilter(model.name)
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar { }
            }

            // === ALBUM GRID VIEW ===
            GridView {
                id: albumGridView
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Kirigami.Units.mediumSpacing
                clip: true
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "grid"
                cellWidth: 180
                cellHeight: 220
                model: albumModel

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
                            color: themeViewBackgroundColor
                            radius: 5
                            border.width: model.coverArtPath ? 2 : 0
                            border.color: themeHighlightColor
                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: model.coverArtPath
                                fillMode: Image.PreserveAspectCrop
                            }
                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 10
                                text: model.name
                                color: themeTextColor
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                                visible: !model.coverArtPath
                            }
                        }
                        Text {
                            y: artContainer.y + artContainer.height + 5
                            width: parent.width
                            text: model.name
                            font.bold: true
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                        Text {
                            y: artContainer.y + artContainer.height + 22
                            width: parent.width
                            text: model.artist
                            font.pixelSize: 12 * fontScale
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            queueManager.addToQueue(Qt.resolvedUrl("file://" + model.filePath), {
                                title: model.name,
                                artist: model.artist,
                                album: model.name,
                                coverArtPath: model.coverArtPath,
                                trackId: model.trackId
                            })
                            coverFlow.state = "queueView"
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar { }
            }

            // === FILE BROWSER VIEW ===
            Item {
                id: fileBrowserView
                anchors.fill: parent
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "browser"

                Item {
                    id: browserSearchBar
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 8
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    height: 44

                    Rectangle {
                        anchors.fill: parent
                        radius: 6
                        color: themeViewBackgroundColor
                        border.color: browserSearchField.activeFocus ? themeHighlightColor : Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.2)
                        border.width: 1
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 6
                            Text { text: "\u{1F50D}"; font.pixelSize: 16; color: Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.5) }
                            TextField {
                                id: browserSearchField
                                Layout.fillWidth: true
                                placeholderText: qsTr("Search library…")
                                color: themeTextColor
                                font.pixelSize: 14 * fontScale
                                background: Item {}
                                leftPadding: 0
                                onTextChanged: {
                                    searchDebounce.restart()
                                }
                            }
                        }
                    }
                    Timer {
                        id: searchDebounce
                        interval: 300
                        onTriggered: trackModel.setSearchQuery(browserSearchField.text)
                    }
                }

                TreeView {
                    id: fileBrowserTree
                    anchors.top: browserSearchBar.bottom
                    anchors.topMargin: 10
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: Kirigami.Units.mediumSpacing
                    clip: true
                    model: fileBrowserModel
                    columnWidthProvider: function(column) { return column === 0 ? 300 : 100 }
                    delegate: ItemDelegate {
                        width: parent.width
                        height: 32
                        text: model.name
                        highlighted: TreeView.isCurrentItem
                        onClicked: {
                            if (model.isDir) {
                                fileBrowserTree.currentIndex = model.index
                                fileBrowserTree.expanded = !fileBrowserTree.expanded
                            } else {
                                queueManager.addToQueue(model.url, {
                                    title: model.name,
                                    artist: "",
                                    album: "",
                                    coverArtPath: "",
                                    trackId: -1
                                })
                                coverFlow.state = "queueView"
                            }
                        }
                    }
                }
            }

            // === VISUALIZER VIEW ===
            VisualizerView {
                id: visualizerView
                anchors.fill: parent
                z: 1
                albumArt: coverFlow.currentAlbumArt
                onClicked: coverFlow.state = "libraryView"
            }

            Rectangle {
                id: gradientRect
                anchors.fill: parent
                z: 0
                gradient: Gradient {
                    GradientStop { position: 0; color: themeBackgroundColor }
                    GradientStop { position: 1; color: themeViewBackgroundColor }
                }
            }

            // === QUEUE VIEW ===
            ListView {
                id: queueListView
                anchors.fill: parent
                z: 2
                visible: false
                model: qQueueModel

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 60
                    color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor

                    Rectangle {
                        anchors.fill: parent
                        color: model.isCurrent ? themeHighlightColor : "transparent"
                        opacity: model.isCurrent ? 0.3 : 0
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 10

                        Rectangle {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            radius: 4
                            color: themeViewBackgroundColor
                            clip: true
                            Image { anchors.fill: parent; source: model.coverArtPath; fillMode: Image.PreserveAspectCrop }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: model.title; font.pixelSize: 14; font.bold: true; color: themeTextColor; Layout.fillWidth: true; elide: Text.ElideRight }
                            Text { text: model.artist; font.pixelSize: 12; color: themeTextColor; Layout.fillWidth: true; elide: Text.ElideRight }
                        }

                        Text {
                            text: formatDuration(model.duration)
                            color: themeTextColor
                            font.pixelSize: 12
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: qQueueModel.playQueueIndex(index)
                    }
                }

                ScrollBar.vertical: ScrollBar { }
            }

            // === PLAYLISTS VIEW ===
            Item {
                id: playlistListView
                anchors.fill: parent
                z: 2
                visible: false

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.mediumSpacing

                    ToolBar {
                        Layout.fillWidth: true
                        RowLayout { anchors.fill: parent; spacing: 10
                            Button { text: qsTr("New Playlist"); onClicked: newPlaylistDialog.open() }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        model: qPlaylistModel

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 60
                            color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 10

                                Text {
                                    text: model.name
                                    font.bold: true
                                    color: themeTextColor
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }

                                Text {
                                    text: model.trackCount + " tracks"
                                    color: themeTextColor
                                    font.pixelSize: 12
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    playlistTracksDialog.playlistId = model.playlistId
                                    playlistTracksDialog.playlistName = model.name
                                    playlistTracksDialog.open()
                                }
                            }
                        }
                        ScrollBar.vertical: ScrollBar { }
                    }
                }

                Dialog {
                    id: newPlaylistDialog
                    title: qsTr("New Playlist")
                    modal: true
                    standardButtons: Dialog.Ok | Dialog.Cancel
                    onAccepted: playlistManager.createPlaylist(playlistNameField.text)
                    ColumnLayout {
                        Label { text: qsTr("Playlist Name:") }
                        TextField { id: playlistNameField }
                    }
                }

                Dialog {
                    id: playlistTracksDialog
                    property qint64 playlistId: -1
                    property string playlistName: ""
                    title: qsTr("Playlist: %1").arg(playlistName)
                    anchors.centerIn: parent
                    width: Math.min(600, parent.width - 40)
                    height: Math.min(500, parent.height - 40)
                    modal: true
                    standardButtons: Dialog.Close

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 10

                        Label {
                            text: qsTr("Tracks in %1").arg(playlistName)
                            font.bold: true
                            color: themeTextColor
                            Layout.fillWidth: true
                        }

                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: [] // playlistManager.getPlaylistTracks(playlistId)
                            delegate: Rectangle {
                                width: ListView.view.width
                                height: 40
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    Text { text: model.title; color: themeTextColor; Layout.fillWidth: true }
                                    Text { text: model.artist; color: themeTextColor; font.pixelSize: 12 }
                                }
                            }
                        }
                    }
                }
            }

            // === WRAPPED VIEW (STATISTICS) ===
            WrappedView {
                id: wrappedView
                anchors.fill: parent
                z: 2
                visible: false
            }

            // Connections for coverFlow state changes
            Connections {
                target: coverFlow
                function onStateChanged(newState) {
                    if (newState === "libraryView") {
                        if (coverFlow.viewMode === "artists") artistModel.refresh()
                        else if (coverFlow.viewMode === "grid") albumModel.refresh()
                        else if (coverFlow.viewMode === "browser") fileBrowserModel.setRootPath(defaultMusicDir)
                    }
                }
            }
        }
    }
}