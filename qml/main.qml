import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: window

    property real fontScale: Math.max(0.8, Math.min(width, height) / 600)
    // Phone surfaces get more compact transport controls
    property real controlScale: Qt.platform.os === "android" ? 0.72 : 1.0
    property string lastfmAuthToken
    property bool selectionMode: false
    property var selectedAlbums: []
    property string lastRouletteAlbumKey: ""
    property string rouletteAlbumName: ""
    property string rouletteAlbumArtist: ""
    property string rouletteAlbumCover: ""
    property bool rouletteHasAlbum: false
    property string queueSaveResult: ""
    // On Android the phone's theme wins: SystemTheme follows the wallpaper
    // (Material You dynamic colors) and the system light/dark mode. Elsewhere
    // SystemTheme.available is false and we keep the Kirigami theme.
    property color themeBackgroundColor: SystemTheme.available ? SystemTheme.backgroundColor : (noPlatformTheme ? "#1a1a1a" : (Kirigami.Theme.backgroundColor || "#1a1a1a"))
    property color themeViewBackgroundColor: SystemTheme.available ? SystemTheme.viewBackgroundColor : (noPlatformTheme ? "#2a2a2a" : (Kirigami.Theme.viewBackgroundColor || "#2a2a2a"))
    property color themeCardBackgroundColor: SystemTheme.available ? SystemTheme.cardBackgroundColor : (noPlatformTheme ? "#333333" : (Kirigami.Theme.alternateBackgroundColor || "#333333"))
    property color themeAlternateBackgroundColor: SystemTheme.available ? SystemTheme.alternateBackgroundColor : (noPlatformTheme ? "#333333" : (Kirigami.Theme.alternateBackgroundColor || "#333333"))
    property color themeHighlightColor: SystemTheme.available ? SystemTheme.highlightColor : (noPlatformTheme ? "#0078d4" : (Kirigami.Theme.highlightColor || "#0078d4"))
    property color themeTextColor: SystemTheme.available ? SystemTheme.textColor : (noPlatformTheme ? "#ffffff" : (Kirigami.Theme.textColor || "#ffffff"))
    property color themeHighlightedTextColor: SystemTheme.available ? SystemTheme.highlightedTextColor : (noPlatformTheme ? "#ffffff" : (Kirigami.Theme.highlightedTextColor || "#ffffff"))
    property color themeButtonBackgroundColor: SystemTheme.available ? SystemTheme.buttonBackgroundColor : (noPlatformTheme ? "#404040" : (Kirigami.Theme.buttonBackgroundColor || "#404040"))
    readonly property bool themeDark: SystemTheme.available ? SystemTheme.dark : themeBackgroundColor.hslLightness < 0.5

    // Qt Quick Controls' Material style (the default QQC2 style on Android)
    // has its own indigo/pink defaults which ignore the app palette — point
    // it at the Material You scheme as well, or toolbars/dialogs/fields come
    // out in stock Material colors that clash with the wallpaper theme.
    Material.theme: themeDark ? Material.Dark : Material.Light
    Material.background: themeBackgroundColor
    Material.foreground: themeTextColor
    Material.primary: themeHighlightColor
    Material.accent: themeHighlightColor

    // Kirigami's automatic mobile toolbar is hidden on Android: it paints its
    // title/handle with its own Header color set (invisible over the wallpaper
    // theme) but still reserves its height above every page. The pages use a
    // custom title bar instead (see androidHeaderComponent below).
    pageStack.globalToolBar.style: Qt.platform.os === "android" ? Kirigami.ApplicationHeaderStyle.None : Kirigami.ApplicationHeaderStyle.Auto

    // NOTE: Kirigami.Theme cannot be overridden reliably from QML: the
    // platform style definition re-applies its own (light) Material colors, so
    // both the automatic header and the stock drawer entries ended up painting
    // black-on-black over the wallpaper palette. All Android chrome below is
    // therefore custom and uses the explicit theme* colors directly.

    readonly property int queueVisualizerTransitionDuration:
        debugBuild && visualizerView.settings.debugInstantQueueVisualizerTransition
        ? 0
        : Math.round(Kirigami.Units.longDuration *
                     (debugBuild ? visualizerView.settings.debugQueueVisualizerDurationFactor : 1.0))

    // Drill into an artist's albums (from the artists view)
    function openArtistView(name) {
        coverFlow.libraryFilter = ""   // clear the top filter on artist click
        coverFlow.viewMode = "grid"
        albumModel.setArtistFilter(name)
    }

    // Swap to the track view of an album (from flow/grid/artist drilldown)
    function openTrackView(name, artist, albumModel) {
        coverFlow.libraryFilter = ""   // clear the top filter on album click
        albumDetailView.selectedAlbum = albumModel
        trackModel.setAlbumFilter(name, artist,
                                  albumModel.musicBrainzAlbumId, albumModel.year)
        coverFlow.state = "albumDetailView"
    }

    // Append a whole album to the queue without playing or replacing it
    function addAlbumToQueue(name, artist, musicBrainzAlbumId, year) {
        var releaseYear = year === undefined || year === null ? -1 : Number(year)
        var tracks = libraryDatabase.getTracksByAlbum(name, artist, -1, 0,
                                                       musicBrainzAlbumId || "", releaseYear)
        var items = []
        for (var i = 0; i < tracks.length; i++) {
            var t = tracks[i]
            items.push({
                title: t.title,
                artist: t.artist,
                album: t.album,
                coverArtPath: t.coverArtPath,
                duration: t.duration,
                url: t.playbackUrl,
                filePath: t.filePath,
                trackNumber: t.trackNumber,
                discNumber: t.discNumber,
                trackId: t.id
            })
        }
        QueueManager.addToQueue(items)
    }

    // Play a whole album: enqueue its tracks and start the first one
    function playAlbumFromLibrary(name, artist, coverArtPath, musicBrainzAlbumId, year) {
        var releaseYear = year === undefined || year === null ? -1 : Number(year)
        var tracks = libraryDatabase.getTracksByAlbum(name, artist, -1, 0,
                                                       musicBrainzAlbumId || "", releaseYear)
        var items = []
        for (var i = 0; i < tracks.length; i++) {
            var t = tracks[i]
            items.push({
                title: t.title,
                artist: t.artist,
                album: t.album,
                coverArtPath: t.coverArtPath,
                duration: t.duration,
                url: t.playbackUrl,
                filePath: t.filePath,
                trackNumber: t.trackNumber,
                discNumber: t.discNumber,
                trackId: t.id
            })
        }
        QueueManager.playNowList(items)
    }

    function spinAlbumRoulette() {
        var albums = libraryDatabase.getAllAlbums()
        var playableAlbums = []
        for (var i = 0; i < albums.length; i++) {
            if (albums[i].trackCount > 0 && albums[i].name)
                playableAlbums.push(albums[i])
        }

        if (playableAlbums.length === 0) {
            rouletteAlbumName = qsTr("Your library is empty")
            rouletteAlbumArtist = qsTr("Add some music, then spin again.")
            rouletteAlbumCover = ""
            rouletteHasAlbum = false
            rouletteReveal.open()
            return
        }

        if (playableAlbums.length > 1) {
            playableAlbums = playableAlbums.filter(function(album) {
                return album.name + "\u0000" + album.artist !== lastRouletteAlbumKey
            })
        }
        var album = playableAlbums[Math.floor(Math.random() * playableAlbums.length)]
        lastRouletteAlbumKey = album.name + "\u0000" + album.artist
        rouletteAlbumName = album.name
        rouletteAlbumArtist = album.artist || ""
        rouletteAlbumCover = album.coverArtPath || ""
        rouletteHasAlbum = true
        rouletteReveal.open()
    }

    function playRouletteAlbum() {
        if (!rouletteHasAlbum)
            return
        playAlbumFromLibrary(rouletteAlbumName, rouletteAlbumArtist, rouletteAlbumCover)
        rouletteReveal.close()
    }

    function formatDuration(ms) {
        if (ms === undefined || ms === null || isNaN(ms) || ms <= 0) return "–"
        var secs = Math.floor(ms / 1000)
        var mins = Math.floor(secs / 60)
        var hours = Math.floor(mins / 60)
        var days = Math.floor(hours / 24)

        if (days > 0) return days + "d " + (hours % 24) + "h"
        if (hours > 0) return hours + "h " + (mins % 60) + "m"
        if (mins > 0) return mins + "m " + (secs % 60) + "s"
        return secs + "s"
    }

    function formatTrackPosition(trackNumber, discNumber) {
        var track = Number(trackNumber)
        if (!isFinite(track) || track <= 0)
            return ""
        var trackLabel = track < 10 ? "0" + track : String(track)
        var disc = Number(discNumber)
        return isFinite(disc) && disc > 0 ? String(disc) + "-" + trackLabel : trackLabel
    }

    function toggleQueueVisualizer() {
        coverFlow.state = coverFlow.state === "visualizerView" ? "queueView" : "visualizerView"
    }

    function animateAlbumArtIntoFlow(sourceItem) {
        if (!sourceItem || !coverFlow.currentAlbumArt || QueueManager.count === 0) {
            coverFlow.state = "visualizerView"
            return
        }

        albumArtTransitionAnimation.stop()
        if (albumArtTransition.targetImage)
            albumArtTransition.targetImage.opacity = 1

        var sourcePoint = sourceItem.mapToItem(window.contentItem, 0, 0)
        albumArtTransition.source = coverFlow.currentAlbumArt
        albumArtTransition.x = sourcePoint.x
        albumArtTransition.y = sourcePoint.y
        albumArtTransition.width = sourceItem.width
        albumArtTransition.height = sourceItem.height
        albumArtTransition.visible = true
        coverFlow.state = "visualizerView"

        Qt.callLater(function() {
            var selectedItem = queueTrackFlow.currentItem
            var targetImage = selectedItem ? selectedItem.coverArtImage : null
            if (!targetImage) {
                albumArtTransition.visible = false
                return
            }

            var targetPoint = targetImage.mapToItem(window.contentItem, 0, 0)
            var targetEnd = targetImage.mapToItem(window.contentItem, targetImage.width, targetImage.height)
            var finalFlowY = Qt.platform.os === "android"
                ? Math.max(16, queueListView.height - queueTrackFlow.seatedOffset)
                : Math.max(16, (queueListView.height - queueTrackFlow.height) / 2)

            albumArtTransition.targetImage = targetImage
            targetImage.opacity = 0
            albumArtTransitionX.to = targetPoint.x
            albumArtTransitionY.to = targetPoint.y + finalFlowY - queueTrackFlow.y
            albumArtTransitionWidth.to = targetEnd.x - targetPoint.x
            albumArtTransitionHeight.to = targetEnd.y - targetPoint.y
            albumArtTransitionAnimation.start()
        })
    }

    function saveCurrentQueueAsPlaylist(name) {
        var playlistName = name.trim()
        var order = QueueManager.playOrder
        if (!playlistName || order.length === 0) {
            queueSaveResult = qsTr("Enter a playlist name and add tracks to the queue first.")
            queueSaveResultDialog.open()
            return
        }

        var playlistId = playlistManager.createPlaylist(playlistName)
        if (playlistId < 0) {
            queueSaveResult = qsTr("Could not create the playlist.")
            queueSaveResultDialog.open()
            return
        }

        var savedCount = 0
        for (var i = 0; i < order.length; i++) {
            var track = order[i]
            if (track.trackId > 0 &&
                playlistManager.addTrackToPlaylist(playlistId, track.trackId, Qt.resolvedUrl(track.url), track)) {
                savedCount++
            }
        }

        queueSaveResult = savedCount === order.length
                          ? qsTr("Saved %1 tracks to '%2'.").arg(savedCount).arg(playlistName)
                          : qsTr("Saved %1 of %2 tracks. Some queue items could not be added to playlists.")
                                .arg(savedCount).arg(order.length)
        queueSaveResultDialog.open()
    }

    // On a phone the OS owns the window size: visibility Maximized on Android
    // (below) lets the platform size the window and re-fit it on rotation —
    // an explicit width/height binding here would fight the platform and, as
    // Qt's Screen attached type has no availableWidth/availableHeight, was
    // silently undefined anyway. Desktop keeps a sane default.
    width: 800
    height: 600
    visible: !startMinimized
    color: themeBackgroundColor
    // Windowed + maximized-state on Android: the platform sizes the window to
    // the (rotating) display and keeps it fitted, which an explicit Windowed
    // geometry or a FullScreen visibility would fight.
    visibility: startFullscreen ? Kirigami.ApplicationWindow.FullScreen
        : (startMinimized ? Kirigami.ApplicationWindow.Minimized
        : (Qt.platform.os === "android" ? Kirigami.ApplicationWindow.Maximized
                                        : Kirigami.ApplicationWindow.Windowed))

    Item {
        id: albumArtTransition
        z: 1000
        visible: false
        property string source: ""
        property Item targetImage: null

        Rectangle {
            anchors.fill: parent
            radius: 6
            color: themeViewBackgroundColor
            clip: true

            Image {
                anchors.fill: parent
                source: albumArtTransition.source
                sourceSize.width: 512
                sourceSize.height: 512
                fillMode: Image.PreserveAspectCrop
            }
        }

        ParallelAnimation {
            id: albumArtTransitionAnimation
            NumberAnimation {
                id: albumArtTransitionX
                target: albumArtTransition
                property: "x"
                duration: window.queueVisualizerTransitionDuration
                easing.type: Easing.InOutCubic
            }
            NumberAnimation {
                id: albumArtTransitionY
                target: albumArtTransition
                property: "y"
                duration: window.queueVisualizerTransitionDuration
                easing.type: Easing.InOutCubic
            }
            NumberAnimation {
                id: albumArtTransitionWidth
                target: albumArtTransition
                property: "width"
                duration: window.queueVisualizerTransitionDuration
                easing.type: Easing.InOutCubic
            }
            NumberAnimation {
                id: albumArtTransitionHeight
                target: albumArtTransition
                property: "height"
                duration: window.queueVisualizerTransitionDuration
                easing.type: Easing.InOutCubic
            }
            onFinished: {
                if (albumArtTransition.targetImage)
                    albumArtTransition.targetImage.opacity = 1
                albumArtTransition.targetImage = null
                albumArtTransition.visible = false
            }
        }
    }

    // Models are now exposed as context properties from C++
    // No need to instantiate them here - they're already created in main.cpp

    // === BACKEND CONNECTIONS ===
    Connections {
        target: libraryScanner
        function onScanProgress(current, total, currentFile) {
            scanProgressBar.value = current
            scanProgressBar.to = total
            scanStatusLabel.text = qsTr("Scanning: %1").arg(currentFile)
        }
        function onScanCompleted(result) {
            scanProgressBar.visible = false
            scanStatusLabel.text = qsTr("Scan complete: %1 files").arg(result.filesFound)
            artistModel.refresh()
            albumModel.refresh()
            trackModel.refresh()
        }
        function onFileAdded(filePath, track) {
            artistModel.refresh()
            albumModel.refresh()
        }
        function onFileRemoved(filePath) {
            artistModel.refresh()
            albumModel.refresh()
        }
    }

    Connections {
        target: MediaPlayerManager
        function onStateChanged() {
            // Update play/pause button
        }
        function onCurrentMetadataChanged() {
            nowPlayingTitle.text = MediaPlayerManager.currentMetadata.title || ""
            nowPlayingArtist.text = MediaPlayerManager.currentMetadata.artist || ""
        }
        function onErrorOccurred(error) {
            console.error("Playback error:", error)
        }
    }

    Connections {
        target: QueueManager
        function onQueueChanged() {
            queueModel.onQueueChanged()
        }
        function onCurrentIndexChanged() {
            queueModel.onCurrentIndexChanged()
        }
    }

    onClosing: function(close) {
        // Android system back leaves the settings view instead of the app
        if (Qt.platform.os === "android" && coverFlow.state === "settingsView") {
            close.accepted = false
            coverFlow.state = "libraryView"
        }
    }

    Popup {
        id: libraryAudioScanOverlay
        parent: Overlay.overlay
        x: Math.max(12, (parent.width - width) / 2)
        y: 12
        width: Math.max(1, Math.min(420, parent.width - 24))
        padding: 14
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose
        visible: QueueManager.gistScanInProgress && QueueManager.gistScanTotal > 0

        background: Rectangle {
            radius: 8
            color: themeViewBackgroundColor
            border.width: 1
            border.color: themeHighlightColor
        }

        contentItem: ColumnLayout {
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("Analyzing library audio features")
                font.bold: true
                color: themeTextColor
                wrapMode: Text.Wrap
            }

            ProgressBar {
                Layout.fillWidth: true
                from: 0
                to: Math.max(1, QueueManager.gistScanTotal)
                value: QueueManager.gistScanCompleted
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("%1 of %2 tracks scanned")
                      .arg(QueueManager.gistScanCompleted)
                      .arg(QueueManager.gistScanTotal)
                color: themeTextColor
                wrapMode: Text.Wrap
            }
        }
    }

    Popup {
        id: rouletteReveal
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(360, parent.width - 32)
        padding: 20
        modal: false
        focus: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            radius: 14
            color: themeViewBackgroundColor
            border.width: 1
            border.color: themeHighlightColor
        }

        contentItem: ColumnLayout {
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: qsTr("THE WHEEL HAS SPOKEN")
                horizontalAlignment: Text.AlignHCenter
                font.bold: true
                color: themeHighlightColor
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 180
                Layout.preferredHeight: 180
                radius: 8
                color: themeAlternateBackgroundColor
                clip: true

                Image {
                    anchors.fill: parent
                    source: rouletteAlbumCover
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: rouletteAlbumCover.length > 0
                }

                Label {
                    anchors.centerIn: parent
                    text: "♫"
                    font.pixelSize: 64
                    color: themeTextColor
                    visible: rouletteAlbumCover.length === 0
                }
            }

            Label {
                Layout.fillWidth: true
                text: rouletteAlbumName
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 20
                font.bold: true
                color: themeTextColor
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                text: rouletteAlbumArtist || qsTr("Unknown artist")
                horizontalAlignment: Text.AlignHCenter
                color: themeTextColor
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8

                Button {
                    text: qsTr("Spin again")
                    icon.name: "media-playlist-shuffle"
                    onClicked: window.spinAlbumRoulette()
                }

                Button {
                    text: qsTr("Play album")
                    icon.name: "media-playback-start"
                    visible: rouletteHasAlbum
                    highlighted: true
                    onClicked: window.playRouletteAlbum()
                }
            }
        }
    }

    // === DIALOGS ===
    Dialog {
        id: removePlaylistDialog
        property string playlistName
        title: qsTr("Remove Playlist")
        width: Math.min(500, window.width - 40)
        standardButtons: Dialog.Ok | Dialog.Cancel
        modal: true
        onAccepted: playlistManager.deletePlaylist(playlistName)
        Label {
            text: qsTr("Are you sure you want to remove the playlist '%1'?").arg(removePlaylistDialog.playlistName)
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            Layout.fillWidth: true
        }
    }

    Dialog {
        id: savePlaylistDialog
        title: qsTr("Save Queue as Playlist")
        standardButtons: Dialog.Save | Dialog.Cancel
        modal: true
        onAccepted: saveCurrentQueueAsPlaylist(savePlaylistNameField.text)
        ColumnLayout {
            Label { text: qsTr("Playlist Name:") }
            TextField { id: savePlaylistNameField }
        }
    }

    Dialog {
        id: queueSaveResultDialog
        title: qsTr("Save Queue")
        width: Math.min(500, window.width - 40)
        standardButtons: Dialog.Ok
        modal: true
        Label {
            text: queueSaveResult
            Layout.fillWidth: true
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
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
        from: 0
        to: 100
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

    // One entry of the Android drawer menu. Explicitly colored because
    // Kirigami's own drawer items use the style theme (black text) and would
    // disappear on the dark wallpaper background.
    component AndroidDrawerEntry: ItemDelegate {
        id: drawerEntry
        required property string glyph
        required property string breezeName
        required property string labelText

        implicitHeight: 52
        leftPadding: 20
        rightPadding: 20

        contentItem: RowLayout {
            spacing: 16
            MIcon {
                glyph: drawerEntry.glyph
                breezeName: drawerEntry.breezeName
                size: 24
                color: window.themeTextColor
            }
            Label {
                text: drawerEntry.labelText
                color: window.themeTextColor
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }
    }

    // Phone seek-bar toggle (shuffle / repeat). On a 360 dp phone the transport
    // row only has room for prev/play/next once the album art and the title
    // column are placed, so these two ride the ends of the progress bar.
    component AndroidSeekToggle: Button {
        id: seekToggle
        required property string glyph
        required property string breezeName
        required property bool active
        required property string tip

        flat: true
        padding: 4
        width: 34
        height: 34
        opacity: active ? 1.0 : 0.65
        contentItem: MIcon {
            glyph: seekToggle.glyph
            breezeName: seekToggle.breezeName
            size: 20 * window.fontScale
            color: seekToggle.active ? window.themeHighlightColor : window.themeTextColor
        }
        ToolTip.visible: hovered
        ToolTip.text: tip
    }

    // === ANDROID TITLE BAR ===
    // The phone header is custom: Kirigami's automatic mobile toolbar paints
    // its title/icons from the style's Header color set (derived from the
    // stock Material colors, not from our wallpaper palette), which left the
    // title and the drawer handle invisible. This header also hosts the page
    // actions as icon-only buttons next to the drawer and the app name.
    Component {
        id: androidHeaderComponent

        Item {
            id: androidHeader
            readonly property real safeTop: SafeArea.margins.top
            implicitHeight: 56 + safeTop
            height: implicitHeight

            Rectangle {
                anchors.fill: parent
                color: window.themeBackgroundColor
            }

            RowLayout {
                anchors.fill: parent
                anchors.topMargin: androidHeader.safeTop
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                spacing: 0

                ToolButton {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    flat: true
                    contentItem: MIcon { glyph: "menu"; breezeName: "application-menu"; size: 24; color: window.themeTextColor }
                    onClicked: window.globalDrawer.open()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Open menu")
                }

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.leftMargin: 6
                    text: qsTr("Quester")
                    color: window.themeTextColor
                    font.pixelSize: 19 * fontScale
                    font.bold: true
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }

                // Library view modes (icon-only)
                ToolButton {
                    visible: coverFlow.state === "libraryView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "view_list"; breezeName: "view-media-track"; size: 22; color: coverFlow.viewMode === "tracks" ? window.themeHighlightColor : window.themeTextColor }
                    onClicked: coverFlow.viewMode = "tracks"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Tracks view")
                }
                ToolButton {
                    visible: coverFlow.state === "libraryView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "grid_view"; breezeName: "view-list-icons"; size: 22; color: coverFlow.viewMode === "grid" ? window.themeHighlightColor : window.themeTextColor }
                    onClicked: coverFlow.viewMode = "grid"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Grid view")
                }
                ToolButton {
                    visible: coverFlow.state === "libraryView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "group"; breezeName: "view-media-artist"; size: 22; color: coverFlow.viewMode === "artists" ? window.themeHighlightColor : window.themeTextColor }
                    onClicked: coverFlow.viewMode = "artists"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Artists view")
                }
                ToolButton {
                    visible: coverFlow.state === "libraryView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "search"; breezeName: "edit-find"; size: 22; color: coverFlow.libraryFilter !== "" ? window.themeHighlightColor : window.themeTextColor }
                    onClicked: { mobileFilterField.text = coverFlow.libraryFilter; mobileFilterPopup.open() }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Filter library")
                }

                // Context actions that used to live in the page toolbar
                ToolButton {
                    visible: coverFlow.state === "queueView" || coverFlow.state === "visualizerView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "playlist_play"; breezeName: "playlist-editor"; size: 22; color: window.themeTextColor }
                    onClicked: coverFlow.openPlaylists()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Playlists")
                }
                ToolButton {
                    visible: coverFlow.state === "playlistsView"
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 40
                    flat: true
                    contentItem: MIcon { glyph: "arrow_back"; breezeName: "go-previous"; size: 22; color: window.themeTextColor }
                    onClicked: coverFlow.state = coverFlow.playlistReturnView
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Back")
                }
            }
        }
    }

    // === GLOBAL DRAWER ===
    globalDrawer: Kirigami.GlobalDrawer {
        // Kirigami >= 6.21 turns a "menu" drawer into a menu mode that
        // disables the drawer and renders stock entries with the style's
        // light-theme colors (invisible here). Android keeps a regular drawer
        // with explicit, wallpaper-themed entries.
        // Menu mode also paints the stock entries with the style's light-theme
        // colors, which with no platform theme means invisible; keep a regular
        // drawer here, exactly as on Android.
        isMenu: Qt.platform.os !== "android" && !noPlatformTheme
        // With menu mode off there is no menu bar to reach these actions through,
        // and the app hides the swipe handle: the drawer becomes unreachable.
        // Show the handle whenever the platform gives us no menu integration.
        handleVisible: noPlatformTheme
        background: Rectangle { color: themeViewBackgroundColor }

        // Desktop entries. On Android these are hidden: the same actions are
        // rendered by the custom topContent list below with explicit colors.
        actions: [
            Kirigami.Action { icon.name: "view-refresh"; text: qsTr("Refresh Library"); visible: Qt.platform.os !== "android"; onTriggered: libraryScanner.rescanAll() },
            Kirigami.Action { icon.name: "document-open-folder"; text: qsTr("Library"); visible: Qt.platform.os !== "android"; onTriggered: coverFlow.state = "libraryView" },
            Kirigami.Action { icon.name: "media-optical-audio"; text: qsTr("Album Roulette"); visible: Qt.platform.os !== "android"; onTriggered: spinAlbumRoulette() },
            Kirigami.Action { icon.name: "view-statistics"; text: qsTr("Wrapped"); visible: Qt.platform.os !== "android"; onTriggered: coverFlow.state = "wrappedView" },
            Kirigami.Action { icon.name: "configure"; text: qsTr("Settings"); visible: Qt.platform.os !== "android"; onTriggered: coverFlow.state = "settingsView" }
        ]

        topContent: [
            ColumnLayout {
                visible: Qt.platform.os === "android"
                spacing: 0
                Layout.fillWidth: true

                AndroidDrawerEntry {
                    glyph: "refresh"
                    breezeName: "view-refresh"
                    labelText: qsTr("Refresh Library")
                    onClicked: { window.globalDrawer.close(); libraryScanner.rescanAll() }
                }
                AndroidDrawerEntry {
                    glyph: "library_music"
                    breezeName: "document-open-folder"
                    labelText: qsTr("Library")
                    onClicked: { window.globalDrawer.close(); coverFlow.state = "libraryView" }
                }
                AndroidDrawerEntry {
                    glyph: "album"
                    breezeName: "media-optical-audio"
                    labelText: qsTr("Album Roulette")
                    onClicked: { window.globalDrawer.close(); spinAlbumRoulette() }
                }
                AndroidDrawerEntry {
                    glyph: "bar_chart"
                    breezeName: "view-statistics"
                    labelText: qsTr("Wrapped")
                    onClicked: { window.globalDrawer.close(); coverFlow.state = "wrappedView" }
                }
                // The phone footer is too narrow for shuffle/repeat buttons
                AndroidDrawerEntry {
                    glyph: "shuffle"
                    breezeName: "media-playlist-shuffle"
                    labelText: QueueManager.shuffle ? qsTr("Shuffle: On") : qsTr("Shuffle: Off")
                    onClicked: { window.globalDrawer.close(); QueueManager.setShuffle(!QueueManager.shuffle) }
                }
                AndroidDrawerEntry {
                    glyph: QueueManager.loopMode === 2 ? "repeat_one" : "repeat"
                    breezeName: QueueManager.loopMode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat"
                    labelText: QueueManager.loopMode === 0 ? qsTr("Repeat: Off") : (QueueManager.loopMode === 1 ? qsTr("Repeat: All") : qsTr("Repeat: One"))
                    onClicked: {
                        window.globalDrawer.close()
                        if (QueueManager.loopMode === 0) QueueManager.setLoopMode(1)
                        else if (QueueManager.loopMode === 1) QueueManager.setLoopMode(2)
                        else QueueManager.setLoopMode(0)
                    }
                }
                AndroidDrawerEntry {
                    glyph: "settings"
                    breezeName: "configure"
                    labelText: qsTr("Settings")
                    onClicked: { window.globalDrawer.close(); coverFlow.state = "settingsView" }
                }
            }
        ]
    }

    // Search entry for the phone (the desktop Filter action lives in the
    // page toolbar, which is hidden on Android).
    Popup {
        id: mobileFilterPopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        modal: true
        width: Math.min(420, parent.width - 32)
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: themeViewBackgroundColor
            radius: 12
            border.width: 1
            border.color: themeHighlightColor
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: qsTr("Filter current view"); color: themeTextColor; font.bold: true }
            TextField {
                id: mobileFilterField
                Layout.fillWidth: true
                placeholderText: qsTr("Filter current view…")
                onTextChanged: {
                    coverFlow.libraryFilter = text
                    mobileFilterDebounce.restart()
                }
            }
        }
        Timer {
            id: mobileFilterDebounce
            interval: 300
            onTriggered: coverFlow.refreshLibraryModeData()
        }
    }

    pageStack.initialPage: Kirigami.Page {
        background: Rectangle { color: themeBackgroundColor }
        property alias coverFlow: coverFlow

        // The Android title bar already reserves the status bar inset; drop
        // the page's top padding so the content starts right below it.
        topPadding: Qt.platform.os === "android" ? 0 : padding + SafeArea.margins.top

        function goToVisualizer() {
            coverFlow.state = "visualizerView"
        }

        title: qsTr("Quester")

        // On Android replace Kirigami's automatic mobile header. Its title
        // and drawer handle take their colors from the style's own Material
        // palette and rendered invisible over the wallpaper background; the
        // custom header above also hosts the page actions as icon-only
        // buttons next to the drawer and the app name.
        globalToolBarStyle: Qt.platform.os === "android" ? Kirigami.ApplicationHeaderStyle.None : Kirigami.ApplicationHeaderStyle.ToolBar
        header: Loader {
            active: Qt.platform.os === "android"
            sourceComponent: androidHeaderComponent
            height: item ? item.implicitHeight : 0
        }

        // Kirigami renders Page.actions in the desktop header toolbar; on
        // Android they are icon-only buttons in the custom title bar and the
        // page action list stays empty (a non-empty list would also add the
        // Material bottom action bar on mobile).
        property list<Kirigami.Action> desktopActions: [
            Kirigami.Action { text: qsTr("Tracks View"); icon.name: "view-media-track"; visible: Qt.platform.os !== "android" && coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "tracks"; onTriggered: coverFlow.viewMode = "tracks" },
            Kirigami.Action { text: qsTr("Grid View"); icon.name: "view-list-icons"; visible: Qt.platform.os !== "android" && coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "grid"; onTriggered: coverFlow.viewMode = "grid" },
            Kirigami.Action { text: qsTr("Artists View"); icon.name: "view-media-artist"; visible: Qt.platform.os !== "android" && coverFlow.state === "libraryView"; checked: coverFlow.viewMode === "artists"; onTriggered: coverFlow.viewMode = "artists" },
            Kirigami.Action {
                text: qsTr("Filter")
                icon.name: "edit-find"
                visible: Qt.platform.os !== "android" && coverFlow.state === "libraryView"
                displayComponent: Kirigami.SearchField {
                    id: libraryFilterField
                    Layout.preferredWidth: 220
                    placeholderText: qsTr("Filter current view…")
                    text: coverFlow.libraryFilter
                    onTextChanged: {
                        if (text !== coverFlow.libraryFilter)
                            coverFlow.libraryFilter = text
                        filterDebounce.restart()
                    }
                    Timer {
                        id: filterDebounce
                        interval: 300
                        onTriggered: coverFlow.refreshLibraryModeData()
                    }
                }
            },
            Kirigami.Action {
                text: qsTr("Playlists")
                icon.name: "playlist-editor"
                visible: Qt.platform.os !== "android" && (coverFlow.state === "queueView" || coverFlow.state === "visualizerView")
                onTriggered: coverFlow.openPlaylists()
            },
            Kirigami.Action {
                text: qsTr("Back")
                icon.name: "go-previous"
                visible: Qt.platform.os !== "android" && coverFlow.state === "playlistsView"
                onTriggered: coverFlow.state = coverFlow.playlistReturnView
            }

        ]
        actions: Qt.platform.os === "android" ? [] : desktopActions

        footer: Item {
            id: bottomControls
            height: Qt.platform.os === "android" ? 84 : 100
            z: 20

            Item {
                id: standardControls
                anchors.fill: parent
                visible: coverFlow.state !== "visualizerView"
                         && coverFlow.state !== "queueView"
                         && coverFlow.state !== "playlistsView"
                         && coverFlow.state !== "libraryView"

                Rectangle {
                    anchors.fill: parent
                    color: themeBackgroundColor
                }

                Slider {
                    id: progressBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    // Leave the ends of the bar free for the Android shuffle and
                    // repeat toggles below.
                    anchors.leftMargin: Qt.platform.os === "android" ? 46 : 20
                    anchors.rightMargin: Qt.platform.os === "android" ? 46 : 20
                    hoverEnabled: true
                    from: 0
                    to: MediaPlayerManager.duration > 0 ? MediaPlayerManager.duration : 1
                    onMoved: MediaPlayerManager.seek(value)

                    Rectangle {
                        parent: progressBar.background
                        width: progressBar.visualPosition * parent.width
                        height: parent.height
                        radius: 3
                        color: themeHighlightColor
                    }

                    Binding on value {
                        when: !progressBar.pressed
                        value: MediaPlayerManager.position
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

                // Android: the two modes that used to be desktop-only text
                // buttons, at the ends of the seek bar.
                AndroidSeekToggle {
                    visible: Qt.platform.os === "android"
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: progressBar.verticalCenter
                    glyph: "shuffle"
                    breezeName: "media-playlist-shuffle"
                    active: QueueManager.shuffle
                    tip: QueueManager.shuffle ? qsTr("Disable shuffle") : qsTr("Enable shuffle")
                    onClicked: QueueManager.setShuffle(!QueueManager.shuffle)
                }
                AndroidSeekToggle {
                    id: standardRepeatToggle
                    visible: Qt.platform.os === "android"
                    property int mode: QueueManager.loopMode
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: progressBar.verticalCenter
                    glyph: mode === 2 ? "repeat_one" : "repeat"
                    breezeName: mode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat"
                    active: mode !== 0
                    tip: mode === 0 ? qsTr("Repeat: Off")
                                    : (mode === 1 ? qsTr("Repeat: All") : qsTr("Repeat: One"))
                    onClicked: {
                        if (mode === 0) QueueManager.setLoopMode(1)
                        else if (mode === 1) QueueManager.setLoopMode(2)
                        else QueueManager.setLoopMode(0)
                    }
                }

                RowLayout {
                    anchors.top: progressBar.bottom
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: Qt.platform.os === "android" ? 16 : 20
                    anchors.rightMargin: Qt.platform.os === "android" ? 16 : 20
                    spacing: Qt.platform.os === "android" ? 12 : 20

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Rectangle {
                            id: footerAlbumArt
                            width: Qt.platform.os === "android" ? 48 : 64
                            height: width
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            color: themeViewBackgroundColor
                            visible: coverFlow.state === "libraryView"
                            radius: 4
                            clip: true
                            Image {
                                anchors.fill: parent
                                source: coverFlow.currentAlbumArt
                                fillMode: Image.PreserveAspectCrop
                            }
                        }

                        ColumnLayout {
                            anchors.left: footerAlbumArt.visible ? footerAlbumArt.right : parent.left
                            anchors.leftMargin: footerAlbumArt.visible ? 12 : 0
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2

                            Text {
                                text: MediaPlayerManager.currentMetadata.title || nowPlayingTitle
                                font.pixelSize: 18 * fontScale
                                font.bold: true
                                color: themeTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            Text {
                                text: {
                                    var meta = MediaPlayerManager.currentMetadata
                                    var line = meta.artist || nowPlayingArtist || ""
                                    if (meta.album) line += (line ? " — " : "") + meta.album
                                    return line
                                }
                                font.pixelSize: 14 * fontScale
                                color: themeTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: window.toggleQueueVisualizer()
                        }
                    }

                    RowLayout { spacing: 8
                        Button {
                            icon.name: QueueManager.shuffle ? "media-playlist-shuffle" : "media-playlist-normal"
                            icon.color: QueueManager.shuffle ? themeHighlightColor : themeTextColor
                            text: QueueManager.shuffle ? qsTr("Shuffle: Enabled") : qsTr("Shuffle: Disabled")
                            highlighted: QueueManager.shuffle
                            flat: !QueueManager.shuffle
                            visible: Qt.platform.os !== "android"
                            onClicked: QueueManager.setShuffle(!QueueManager.shuffle)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Toggle shuffle")
                        }
                        Button {
                            contentItem: MIcon { glyph: "skip_previous"; breezeName: "media-skip-backward"; size: 22 * fontScale; color: themeTextColor }
                            flat: true
                            Layout.preferredWidth: Qt.platform.os === "android" ? 40 : -1
                            Layout.preferredHeight: Qt.platform.os === "android" ? 40 : -1
                            onClicked: MediaPlayerManager.previous()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Previous")
                        }
                        Button {
                            contentItem: MIcon { glyph: MediaPlayerManager.state === MediaPlayerManager.Playing ? "pause" : "play_arrow"; breezeName: MediaPlayerManager.state === MediaPlayerManager.Playing ? "media-playback-pause" : "media-playback-start"; size: 24 * fontScale; color: themeHighlightedTextColor }
                            // Anchor the disc to the glyph, not to the button: the
                            // button can be wider/taller than the icon, and the
                            // footer row clips anything that overflows it.
                            background: Rectangle { anchors.centerIn: parent.contentItem; width: Math.min(parent.width, parent.height); height: width; radius: width / 2; color: themeHighlightColor }
                            Layout.preferredWidth: Qt.platform.os === "android" ? 52 : 48
                            Layout.preferredHeight: Qt.platform.os === "android" ? 52 : 48
                            onClicked: MediaPlayerManager.state === MediaPlayerManager.Playing ? MediaPlayerManager.pause() : MediaPlayerManager.play()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Play/Pause")
                        }
                        Button {
                            contentItem: MIcon { glyph: "skip_next"; breezeName: "media-skip-forward"; size: 22 * fontScale; color: themeTextColor }
                            flat: true
                            Layout.preferredWidth: Qt.platform.os === "android" ? 40 : -1
                            Layout.preferredHeight: Qt.platform.os === "android" ? 40 : -1
                            onClicked: MediaPlayerManager.next()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Next")
                        }
                        Button {
                            id: repeatButton
                            property int mode: QueueManager.loopMode
                            // The MIcon is a separate component scope: it cannot
                            // see the Button's `mode` property, so resolve the
                            // icon through the button id.
                            contentItem: MIcon { glyph: repeatButton.mode === 2 ? "repeat_one" : "repeat"; breezeName: repeatButton.mode === 1 ? "media-playlist-repeat" : (repeatButton.mode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat"); size: 20 * fontScale; color: repeatButton.mode === 0 ? themeTextColor : themeHighlightColor }
                            opacity: mode === 0 ? 0.6 : 1
                            flat: true
                            visible: Qt.platform.os !== "android"
                            onClicked: {
                                if (mode === 0) QueueManager.setLoopMode(1)
                                else if (mode === 1) QueueManager.setLoopMode(2)
                                else QueueManager.setLoopMode(0)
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
                         || coverFlow.state === "queueView"
                         || coverFlow.state === "playlistsView"
                         || coverFlow.state === "libraryView"

                Rectangle { anchors.fill: parent; color: themeBackgroundColor }

                Slider {
                    id: unifiedProgressBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: Qt.platform.os === "android" ? 46 : 20
                    anchors.rightMargin: Qt.platform.os === "android" ? 46 : 20
                    hoverEnabled: true
                    from: 0
                    to: MediaPlayerManager.duration > 0 ? MediaPlayerManager.duration : 1
                    onMoved: MediaPlayerManager.seek(value)

                    Rectangle {
                        parent: unifiedProgressBar.background
                        width: unifiedProgressBar.visualPosition * parent.width
                        height: parent.height
                        radius: 3
                        color: themeHighlightColor
                    }

                    Binding on value {
                        when: !unifiedProgressBar.pressed
                        value: MediaPlayerManager.position
                    }

                    background: Rectangle {
                        x: unifiedProgressBar.leftPadding
                        y: unifiedProgressBar.topPadding + unifiedProgressBar.availableHeight / 2 - height / 2
                        implicitWidth: 200
                        implicitHeight: 6
                        width: unifiedProgressBar.availableWidth
                        height: implicitHeight
                        color: Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.2)
                        radius: 3
                    }

                    handle: Rectangle {
                        x: unifiedProgressBar.leftPadding + unifiedProgressBar.visualPosition * (unifiedProgressBar.availableWidth - width)
                        y: unifiedProgressBar.topPadding + unifiedProgressBar.availableHeight / 2 - height / 2
                        implicitWidth: 16
                        implicitHeight: 16
                        radius: 8
                        color: themeHighlightColor
                        border.color: Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.2)
                        border.width: 1
                        visible: unifiedProgressBar.pressed || unifiedProgressBar.hovered
                    }
                }

                // Same treatment as the other phone footer: shuffle and repeat
                // at the ends of the seek bar.
                AndroidSeekToggle {
                    visible: Qt.platform.os === "android"
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: unifiedProgressBar.verticalCenter
                    glyph: "shuffle"
                    breezeName: "media-playlist-shuffle"
                    active: QueueManager.shuffle
                    tip: QueueManager.shuffle ? qsTr("Disable shuffle") : qsTr("Enable shuffle")
                    onClicked: QueueManager.setShuffle(!QueueManager.shuffle)
                }
                AndroidSeekToggle {
                    id: unifiedRepeatToggle
                    visible: Qt.platform.os === "android"
                    property int mode: QueueManager.loopMode
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: unifiedProgressBar.verticalCenter
                    glyph: mode === 2 ? "repeat_one" : "repeat"
                    breezeName: mode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat"
                    active: mode !== 0
                    tip: mode === 0 ? qsTr("Repeat: Off")
                                    : (mode === 1 ? qsTr("Repeat: All") : qsTr("Repeat: One"))
                    onClicked: {
                        if (mode === 0) QueueManager.setLoopMode(1)
                        else if (mode === 1) QueueManager.setLoopMode(2)
                        else QueueManager.setLoopMode(0)
                    }
                }

                Button {
                    anchors.left: parent.left
                    anchors.leftMargin: Qt.platform.os === "android" ? 12 : 20
                    anchors.top: unifiedProgressBar.bottom
                    anchors.bottom: parent.bottom
                    visible: coverFlow.state !== "libraryView"
                    text: qsTr("Back")
                    icon.name: "go-previous"
                    icon.color: themeTextColor
                    onClicked: coverFlow.state = "libraryView"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Return to library")
                }

                Rectangle {
                    id: libraryAlbumArt
                    width: Qt.platform.os === "android" ? 48 : 64
                    height: width
                    anchors.left: parent.left
                    anchors.leftMargin: Qt.platform.os === "android" ? 16 : 20
                    anchors.top: unifiedProgressBar.bottom
                    anchors.topMargin: Qt.platform.os === "android" ? 2 : 4
                    visible: coverFlow.state === "libraryView"
                    color: themeViewBackgroundColor
                    radius: 4
                    clip: true
                    Image {
                        anchors.fill: parent
                        source: coverFlow.currentAlbumArt
                        fillMode: Image.PreserveAspectCrop
                    }
                    TapHandler {
                        onTapped: window.animateAlbumArtIntoFlow(libraryAlbumArt)
                    }
                }

                RowLayout {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: unifiedProgressBar.bottom
                    anchors.bottom: parent.bottom
                    spacing: Qt.platform.os === "android" ? 8 : 10 * controlScale

                    Button {
                        contentItem: MIcon { glyph: "shuffle"; breezeName: QueueManager.shuffle ? "media-playlist-shuffle" : "media-playlist-normal"; size: 26 * controlScale * fontScale; color: QueueManager.shuffle ? themeHighlightColor : themeTextColor }
                        flat: true
                        visible: Qt.platform.os !== "android"
                        onClicked: QueueManager.setShuffle(!QueueManager.shuffle)
                        ToolTip.visible: hovered
                        ToolTip.text: QueueManager.shuffle ? qsTr("Disable shuffle") : qsTr("Enable shuffle")
                    }
                    Button {
                        contentItem: MIcon { glyph: "skip_previous"; breezeName: "media-skip-backward"; size: 32 * controlScale * fontScale; color: themeTextColor }
                        flat: true
                        Layout.preferredWidth: Qt.platform.os === "android" ? 40 : -1
                        Layout.preferredHeight: Qt.platform.os === "android" ? 40 : -1
                        onClicked: MediaPlayerManager.previous()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Previous")
                    }
                    Button {
                        contentItem: MIcon { glyph: MediaPlayerManager.state === MediaPlayerManager.Playing ? "pause" : "play_arrow"; breezeName: MediaPlayerManager.state === MediaPlayerManager.Playing ? "media-playback-pause" : "media-playback-start"; size: Qt.platform.os === "android" ? 48 * controlScale * fontScale : Math.min(48 * controlScale * fontScale, 52); color: themeHighlightedTextColor }
                        // Keep the disc centered on the glyph and inside the
                        // footer: previously the background was as tall as the
                        // oversized button and got clipped at the footer edge.
                        background: Rectangle { anchors.centerIn: parent.contentItem; width: Math.min(parent.width, parent.height); height: width; radius: width / 2; color: themeHighlightColor }
                        Layout.preferredWidth: Qt.platform.os === "android" ? 52 : 60
                        Layout.preferredHeight: Qt.platform.os === "android" ? 52 : 60
                        onClicked: MediaPlayerManager.state === MediaPlayerManager.Playing
                                   ? MediaPlayerManager.pause() : MediaPlayerManager.play()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Play/Pause")
                    }
                    Button {
                        contentItem: MIcon { glyph: "skip_next"; breezeName: "media-skip-forward"; size: 32 * controlScale * fontScale; color: themeTextColor }
                        flat: true
                        Layout.preferredWidth: Qt.platform.os === "android" ? 40 : -1
                        Layout.preferredHeight: Qt.platform.os === "android" ? 40 : -1
                        onClicked: MediaPlayerManager.next()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Next")
                    }
                    Button {
                        id: unifiedRepeatButton
                        property int mode: QueueManager.loopMode
                        // Same scope rule as the compact footer: the MIcon
                        // cannot see the Button's `mode` without an id.
                        contentItem: MIcon { glyph: unifiedRepeatButton.mode === 2 ? "repeat_one" : "repeat"; breezeName: unifiedRepeatButton.mode === 2 ? "media-playlist-repeat-song" : "media-playlist-repeat"; size: 26 * controlScale * fontScale; color: unifiedRepeatButton.mode === 0 ? themeTextColor : themeHighlightColor }
                        opacity: mode === 0 ? 0.6 : 1
                        flat: true
                        visible: Qt.platform.os !== "android"
                        onClicked: {
                            if (mode === 0) QueueManager.setLoopMode(1)
                            else if (mode === 1) QueueManager.setLoopMode(2)
                            else QueueManager.setLoopMode(0)
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: mode === 0 ? qsTr("Repeat: Off")
                                                  : (mode === 1 ? qsTr("Repeat: All") : qsTr("Repeat: One"))
                    }
                }

                ColumnLayout {
                    anchors.right: parent.right
                    anchors.rightMargin: Qt.platform.os === "android" ? 12 : 20
                    anchors.top: unifiedProgressBar.bottom
                    anchors.bottom: parent.bottom
                    width: Qt.platform.os === "android" ? Math.min(84, parent.width * 0.24)
                                                       : Math.min(200, parent.width * 0.25)
                    spacing: 2
                    Text {
                        text: MediaPlayerManager.currentMetadata.title || nowPlayingTitle
                        font.pixelSize: 16 * fontScale
                        font.bold: true
                        color: themeTextColor
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                    }
                    Text {
                        text: MediaPlayerManager.currentMetadata.artist || nowPlayingArtist
                        font.pixelSize: 12 * fontScale
                        color: themeTextColor
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                    }
                    TapHandler {
                        enabled: coverFlow.state === "libraryView"
                                 || coverFlow.state === "queueView"
                                 || coverFlow.state === "visualizerView"
                        onTapped: window.toggleQueueVisualizer()
                    }
                }
            }
        }

        Item {
            id: coverFlow
            objectName: "coverFlow"
            property string viewMode: startViewMode === "flow" ? "tracks" : (startViewMode || "tracks")
            property string playlistReturnView: "libraryView"
            // Where Back returns to. One slot, in memory only: the view tree is two
            // levels deep, so a stack would never reach a second frame.
            property string previousView: ""

            // Navigate to a view, remembering where the user came from. Going to the
            // library root clears the slot: there is nothing to back out of again.
            function goView(name) {
                if (name === state)
                    return
                previousView = name === "libraryView" ? "" : state
                state = name
            }

            // Leave the current view for the one it was reached from. The slot is
            // consumed, so a second Back falls through to the library.
            function goBack() {
                var target = previousView || "libraryView"
                previousView = ""
                state = target
                if (state !== "albumDetailView")
                    albumDetailView.selectedAlbum = null
            }
            // Text of the "Filter current view" field (owned here so
            // refreshLibraryModeData can always read it)
            property string libraryFilter: ""
            // Cover of the now-playing track; consumed by the footer thumbnail
            // and the visualizer backdrop. Updates via currentMetadataChanged.
            property string currentAlbumArt: {
                var meta = MediaPlayerManager.currentMetadata
                return (meta && meta.coverArtPath) ? meta.coverArtPath : ""
            }

            function openPlaylists() {
                playlistReturnView = state
                state = "playlistsView"
            }

            // Refresh the data backing the current library mode
            function refreshLibraryModeData() {
                const f = libraryFilter
                if (viewMode === "artists") {
                    artistModel.setSearchQuery(f)
                    albumModel.setSearchQuery("")
                    albumModel.setArtistFilter("")
                } else if (viewMode === "tracks") {
                    trackModel.setSearchQuery(f)
                    albumModel.setSearchQuery("")
                    albumModel.setArtistFilter("")
                    artistModel.setSearchQuery("")
                } else {
                    // Keeps any artist drilldown filter set by the artists view
                    // (set right after the viewMode change) combined with f
                    albumModel.setSearchQuery(f)
                    artistModel.setSearchQuery("")
                }
            }

            anchors.fill: parent
            state: {
                if (startView === "visualizer") return "visualizerView"
                if (startView === "queue") return "queueView"
                if (startView === "playlists") return "playlistsView"
                if (startView === "wrapped") return "wrappedView"
                if (startView === "settings") return "settingsView"
                return "libraryView"
            }
            states: [
                State {
                    name: "libraryView"
                    PropertyChanges { target: visualizerView; opacity: 0; visible: false }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                },
                State {
                    name: "visualizerView"
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 1; visible: true }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                },
                State {
                    name: "queueView"
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: queueListView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                },
                State {
                    name: "playlistsView"
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: playlistListView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                },
                State {
                    name: "wrappedView"
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: wrappedView; visible: true }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: albumDetailView; opacity: 0; visible: false }
                },
                State {
                    name: "albumDetailView"
                    PropertyChanges { target: visualizerView; opacity: 1; visible: true }
                    PropertyChanges { target: albumDetailView; opacity: 1; visible: true }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                },
                State {
                    name: "settingsView"
                    PropertyChanges { target: visualizerView; opacity: 0; visible: false }
                    PropertyChanges { target: wrappedView; visible: false }
                    PropertyChanges { target: queueListView; opacity: 0; visible: false }
                    PropertyChanges { target: playlistListView; opacity: 0; visible: false }
                    PropertyChanges { target: albumDetailView; opacity: 0; visible: false }
                    PropertyChanges { target: settingsView; opacity: 1; visible: true }
                }
            ]

            // === TRACKS VIEW (full library track list) ===
            ListView {
                id: tracksView
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Kirigami.Units.mediumSpacing
                clip: true
                z: 2
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "tracks"
                model: trackModel

                delegate: Rectangle {
                    width: ListView.view.width
                    height: Math.max(52, trackTextColumn.implicitHeight + 12)
                    radius: 4
                    color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor

                    MouseArea {
                        anchors.fill: parent
                        onClicked: QueueManager.playNow(model.playbackUrl, {
                            title: model.title,
                            artist: model.artist,
                            album: model.album,
                            coverArtPath: model.coverArtPath,
                            duration: model.duration,
                            filePath: model.filePath,
                            trackId: model.trackId
                        })
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        anchors.leftMargin: 10
                        spacing: 10

                        Rectangle {
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 40
                            radius: 4
                            color: themeBackgroundColor
                            clip: true
                            Image {
                                anchors.fill: parent
                                source: model.coverArtPath || ""
                                fillMode: Image.PreserveAspectCrop
                            }
                        }

                        ColumnLayout {
                            id: trackTextColumn
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: model.title
                                font.bold: true
                                color: themeTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                font.pixelSize: 13
                            }
                            Text {
                                text: model.artist + " — " + model.album
                                font.pixelSize: 11
                                color: themeTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }

                        Text {
                            text: formatDuration(model.duration)
                            color: themeTextColor
                            font.pixelSize: 11
                        }

                        Button {
                            icon.name: "list-add"
                            flat: true
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Add to Queue")
                            onClicked: QueueManager.addToQueue(model.playbackUrl, {
                                title: model.title,
                                artist: model.artist,
                                album: model.album,
                                coverArtPath: model.coverArtPath,
                                duration: model.duration,
                                filePath: model.filePath,
                                trackId: model.trackId
                            })
                        }
                    }
                }

                ScrollBar.vertical: ScrollBar { }
            }

            // === ARTIST GRID VIEW ===
            GridView {
                id: artistGridView
                objectName: "artistGridView"
                z: 2
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Kirigami.Units.mediumSpacing
                clip: true
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "artists"
                cellWidth: Qt.platform.os === "android" ? width / 2 : 180
                cellHeight: Qt.platform.os === "android" ? width / 2 * 215 / 180 : 215
                model: artistModel

                delegate: Item {
                    required property string name
                    required property var coverArtPath
                    width: artistGridView.cellWidth
                    height: artistGridView.cellHeight

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.mediumSpacing
                        color: "transparent"

                        Rectangle {
                            id: artistImageContainer
                            height: width
                            width: parent.width - 34
                            anchors.top: parent.top
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: themeViewBackgroundColor
                            radius: 5
                            border.width: coverArtPath ? 2 : 0
                            border.color: themeHighlightColor
                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: coverArtPath || ""
                                fillMode: Image.PreserveAspectCrop
                            }
                        }
                        Text {
                            y: artistImageContainer.y + artistImageContainer.height + 5
                            width: parent.width
                            text: name
                            font.bold: true
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                artistContextMenu.popup(mouse.x, mouse.y)
                                return
                            }
                            window.openArtistView(name)
                        }
                        // Touch has no right button: a long tap is the
                        // right-click action. MouseArea suppresses the
                        // following click once pressAndHold is handled.
                        onPressAndHold: function(mouse) {
                            artistContextMenu.popup(mouse.x, mouse.y)
                        }

                        Menu {
                            id: artistContextMenu

                            MenuItem {
                                text: qsTr("View Albums")
                                onTriggered: window.openArtistView(name)
                            }
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar { }
            }

            // === ALBUM GRID VIEW ===
            GridView {
                id: albumGridView
                objectName: "albumGridView"
                z: 2
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Kirigami.Units.mediumSpacing
                clip: true
                visible: coverFlow.state === "libraryView" && coverFlow.viewMode === "grid"
                // On a phone the grid is exactly 2 columns wide
                cellWidth: Qt.platform.os === "android" ? width / 2 : 180
                cellHeight: Qt.platform.os === "android" ? width / 2 * 215 / 180 : 215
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
                            width: parent.width - 34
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
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                horizontalAlignment: Text.AlignHCenter
                                visible: !model.coverArtPath
                            }
                        }
                        Text {
                            y: artContainer.y + artContainer.height + 5
                            width: parent.width
                            height: 32
                            text: model.name
                            font.bold: true
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                        Text {
                            y: artContainer.y + artContainer.height + 38
                            width: parent.width
                            height: 28
                            text: model.artist
                            font.pixelSize: 12 * fontScale
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: themeTextColor
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                albumContextMenu.popup(mouse.x, mouse.y)
                                return
                            }
                            openTrackView(model.name, model.artist, model)
                        }
                        // Long tap = right click (see the artist delegate).
                        onPressAndHold: function(mouse) {
                            albumContextMenu.popup(mouse.x, mouse.y)
                        }

                        Menu {
                            id: albumContextMenu

                            MenuItem {
                                text: qsTr("Play Album")
                                onTriggered: playAlbumFromLibrary(model.name, model.artist,
                                                                  model.coverArtPath,
                                                                  model.musicBrainzAlbumId,
                                                                  model.year)
                            }
                            MenuItem {
                                text: qsTr("Add Album to Queue")
                                onTriggered: addAlbumToQueue(model.name, model.artist,
                                                             model.musicBrainzAlbumId,
                                                             model.year)
                            }
                            MenuItem {
                                text: qsTr("View Tracks")
                                onTriggered: openTrackView(model.name, model.artist, model)
                            }
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar { }
            }

            // === VISUALIZER VIEW ===
            VisualizerView {
                id: visualizerView
                anchors.fill: parent
                z: 1
                albumArt: coverFlow.currentAlbumArt
                onClicked: coverFlow.state = "libraryView"
            }


            // === QUEUE VIEW (unified with visualizer; cover-flow of tracks) ===
            Item {
                id: queueListView
                anchors.fill: parent
                z: 2
                visible: coverFlow.state === "queueView" || coverFlow.state === "visualizerView"
                clip: true

                property var tracks: []
                property int selectedTrackIndex: 0
                property int preferredTrackQueueIndex: -1
                property int selectedNextQueueIndex: -1
                property bool followingPlayback: false
                property bool rebuildingTracks: false
                property bool trackSelectionPending: false

                function setFlowIndex(index) {
                    if (queueTrackFlow.currentIndex === index)
                        return
                    followingPlayback = true
                    queueTrackFlow.currentIndex = index
                    followingPlayback = false
                }

                function rebuildTracks() {
                    trackSelectionPending = false
                    rebuildingTracks = true
                    tracks = QueueManager.playOrder
                    selectedNextQueueIndex = QueueManager.nextQueueIndex
                    if (selectedNextQueueIndex < 0)
                        preferredTrackQueueIndex = -1
                    if (selectedTrackIndex >= tracks.length)
                        selectedTrackIndex = Math.max(0, tracks.length - 1)
                    followCurrentTrack()
                    updateQueueTracksModel()
                    rebuildingTracks = false
                    console.log("QUEUE-TRACKS rebuilt: tracks =", tracks.length,
                                "| qQueueModel.count =", qQueueModel.count,
                                "| first title:", (QueueManager.playOrder.length > 0
                                                     ? QueueManager.playOrder[0].title : "<none>"),
                                "| selected track:", selectedTrackIndex,
                                "| panel rows:", queueTracksModel.count)
                }

                function trackIndexForQueueIndex(queueIndex) {
                    for (var i = 0; i < tracks.length; i++) {
                        if (tracks[i].queueIndex === queueIndex)
                            return i
                    }
                    return -1
                }

                function followCurrentTrack() {
                    if (preferredTrackQueueIndex >= 0) {
                        var preferredIndex = trackIndexForQueueIndex(preferredTrackQueueIndex)
                        if (preferredIndex >= 0) {
                            selectedTrackIndex = preferredIndex
                            setFlowIndex(preferredIndex)
                            return
                        }
                        preferredTrackQueueIndex = -1
                    }
                    var position = QueueManager.playOrderPosition
                    if (position >= 0 && position < tracks.length) {
                        selectedTrackIndex = position
                        setFlowIndex(position)
                    }
                }

                function selectTrackAsNext(index) {
                    var track = tracks[index]
                    if (!track)
                        return
                    selectedTrackIndex = index
                    setFlowIndex(index)
                    QueueManager.setNextTrack(track.queueIndex)
                    selectedNextQueueIndex = QueueManager.nextQueueIndex
                    preferredTrackQueueIndex = selectedNextQueueIndex
                    updateQueueTracksModel()
                }

                ListModel { id: queueTracksModel
                  objectName: "queueTracksModel" }

                function updateQueueTracksModel() {
                    queueTracksModel.clear()
                    if (!qQueueModel)
                        return
                    for (var i = 0; i < tracks.length; i++) {
                        var t = tracks[i]
                        queueTracksModel.append({
                            playOrderIndex: i,
                            queueIndex: t.queueIndex,
                            title: t.title || "",
                            artist: t.artist || "",
                            trackNumber: t.trackNumber || 0,
                            discNumber: t.discNumber || 0,
                            duration: (t.duration !== undefined && t.duration !== null) ? t.duration : 0,
                            isCurrent: t.queueIndex === QueueManager.currentIndex,
                            isNext: t.queueIndex === QueueManager.nextQueueIndex &&
                                    t.queueIndex !== QueueManager.currentIndex,
                            isSelected: i === selectedTrackIndex
                        })
                    }
                }

                Connections {
                    target: qQueueModel
                    function onCountChanged() { queueListView.rebuildTracks() }
                }
                Connections {
                    target: QueueManager
                    function onPlayOrderChanged() { queueListView.rebuildTracks() }
                    function onCurrentIndexChanged() {
                        queueListView.selectedNextQueueIndex = QueueManager.nextQueueIndex
                        if (queueListView.selectedNextQueueIndex < 0)
                            queueListView.preferredTrackQueueIndex = -1
                        queueListView.followCurrentTrack()
                        queueListView.updateQueueTracksModel()
                    }
                    function onNextQueueIndexChanged() {
                        queueListView.selectedNextQueueIndex = QueueManager.nextQueueIndex
                        queueListView.preferredTrackQueueIndex = QueueManager.nextQueueIndex
                        queueListView.followCurrentTrack()
                        queueListView.updateQueueTracksModel()
                    }
                }
                Component.onCompleted: rebuildTracks()

                // --- Cover flow (one cover per queued track) ---
                PathView {
                    id: queueTrackFlow
                    anchors.horizontalCenter: parent.horizontalCenter
                    // Distance from this flow's top to the bottom of the
                    // centre cover (170 px delegate scaled 1.2x around the
                    // path's mid y of 105). Used to seat the flow on the
                    // bottom edge or on the queue panel without a gap.
                    readonly property real seatedOffset: 105 + (170 * 1.2) / 2
                    // On Android keep the covers out of the middle of the
                    // screen: sit at the bottom of the content area, or
                    // directly on top of the queue panel when it is shown.
                    // Desktop keeps the previous top/centred placement.
                    y: {
                        if (Qt.platform.os !== "android")
                            return coverFlow.state === "visualizerView"
                                   ? Math.max(16, (parent.height - height) / 2) : 16
                        if (coverFlow.state === "queueView")
                            return Math.max(16, parent.height - queueTracksPanel.height - seatedOffset)
                        if (coverFlow.state === "visualizerView")
                            return Math.max(16, parent.height - seatedOffset)
                        return 16
                    }
                    width: parent.width
                    height: 230
                    model: queueListView.tracks.length
                    clip: false
                    pathItemCount: { var c = Math.floor(width / 150); return Math.max(5, c % 2 === 0 ? c + 1 : c); }
                    preferredHighlightBegin: 0.5
                    preferredHighlightEnd: 0.5
                    highlightRangeMode: PathView.StrictlyEnforceRange
                    Behavior on y {
                        NumberAnimation {
                            duration: window.queueVisualizerTransitionDuration
                            easing.type: Easing.InOutCubic
                        }
                    }
                    onCurrentIndexChanged: {
                        queueListView.selectedTrackIndex = currentIndex
                        queueListView.updateQueueTracksModel()
                        if (!queueListView.followingPlayback && !queueListView.rebuildingTracks)
                            queueListView.trackSelectionPending = true
                    }
                    onMovementEnded: {
                        if (queueListView.trackSelectionPending) {
                            queueListView.trackSelectionPending = false
                            queueListView.selectTrackAsNext(currentIndex)
                        }
                    }

                    delegate: Item {
                        property alias coverArtImage: trackCoverArt
                        width: 170
                        height: 170
                        scale: PathView.iconScale !== undefined ? PathView.iconScale : 1
                        opacity: PathView.iconOpacity !== undefined ? PathView.iconOpacity : 1
                        z: PathView.z !== undefined ? PathView.z : 0

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 2
                            radius: 5
                            color: Qt.rgba(themeViewBackgroundColor.r, themeViewBackgroundColor.g, themeViewBackgroundColor.b, 0.75)
                            border.width: queueTrackFlow.currentIndex === index ? 2 : 0
                            border.color: themeHighlightColor
                            clip: true

                            Image {
                                id: trackCoverArt
                                anchors.fill: parent
                                anchors.margins: 2
                                source: (queueListView.tracks[index] && queueListView.tracks[index].coverArtPath) || ""
                                fillMode: Image.PreserveAspectCrop
                            }
                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 12
                                text: (queueListView.tracks[index] &&
                                       (queueListView.tracks[index].title || queueListView.tracks[index].album)) || ""
                                color: themeTextColor
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                horizontalAlignment: Text.AlignHCenter
                                visible: !(queueListView.tracks[index] && queueListView.tracks[index].coverArtPath)
                            }
                        }

                        // Queue position badge
                        Rectangle {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 8
                            width: Math.max(20, countLabel.implicitWidth + 10)
                            height: 20
                            radius: 10
                            color: Qt.rgba(0, 0, 0, 0.65)
                            Text {
                                id: countLabel
                                anchors.centerIn: parent
                                text: (index + 1) + ""
                                color: themeTextColor
                                font.pixelSize: 11
                            }
                        }

                        TapHandler {
                            onTapped: {
                                if (queueTrackFlow.currentIndex !== index)
                                    queueTrackFlow.currentIndex = index
                                queueListView.trackSelectionPending = false
                                queueListView.selectTrackAsNext(index)
                                coverFlow.state = coverFlow.state === "visualizerView"
                                                 ? "queueView" : "visualizerView"
                            }
                        }
                    }

                    path: Path {
                        startX: 0; startY: 105
                        PathAttribute { name: "iconScale"; value: 0.5 }
                        PathAttribute { name: "iconOpacity"; value: 0.6 }
                        PathAttribute { name: "z"; value: 0 }
                        PathLine { x: queueTrackFlow.width * 0.5; y: 105 }
                        PathAttribute { name: "iconScale"; value: 1.2 }
                        PathAttribute { name: "iconOpacity"; value: 1 }
                        PathAttribute { name: "z"; value: 100 }
                        PathLine { x: queueTrackFlow.width; y: 105 }
                        PathAttribute { name: "iconScale"; value: 0.5 }
                        PathAttribute { name: "iconOpacity"; value: 0.6 }
                        PathAttribute { name: "z"; value: 0 }
                    }
                }

                // --- Selected track info + full queue list panel (translucent) ---
                Rectangle {
                    id: queueTracksPanel
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 250
                    y: coverFlow.state === "queueView" ? parent.height - height : parent.height
                    visible: coverFlow.state === "queueView" || coverFlow.state === "visualizerView"
                    color: Qt.rgba(themeViewBackgroundColor.r, themeViewBackgroundColor.g, themeViewBackgroundColor.b, 0.55)
                    Behavior on y {
                        NumberAnimation {
                            duration: window.queueVisualizerTransitionDuration
                            easing.type: Easing.InOutCubic
                        }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Track %1 of %2").arg(queueListView.selectedTrackIndex + 1).arg(queueListView.tracks.length)
                                    font.pixelSize: 11
                                    color: themeHighlightColor
                                    visible: queueListView.tracks.length > 0
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: {
                                        var track = queueListView.tracks[queueListView.selectedTrackIndex]
                                        if (!track) return qsTr("Queue is empty")
                                        var line = track.title || track.album || qsTr("Untitled track")
                                        if (track.artist) line += "  ·  " + track.artist
                                        return line
                                    }
                                    font.bold: true
                                    font.pixelSize: 15
                                    color: themeTextColor
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                            }

                            Button {
                                text: qsTr("Save Queue")
                                icon.name: "document-save"
                                enabled: QueueManager.count > 0
                                onClicked: savePlaylistDialog.open()
                            }

                            Button {
                                text: qsTr("Clear Queue")
                                enabled: QueueManager.count > 0
                                onClicked: QueueManager.clearQueue()
                            }
                        }

                        ListView {
                            id: queueTracksList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: queueTracksModel

                            delegate: Rectangle {
                                required property int index
                                required property int queueIndex
                                required property bool isCurrent
                                required property bool isNext
                                required property bool isSelected
                                required property string title
                                required property string artist
                                required property var trackNumber
                                required property var discNumber
                                required property var duration
                                width: ListView.view.width
                                height: Math.max(42, queueTrackText.implicitHeight + 12)
                                radius: 4
                                color: isCurrent
                                       ? Qt.rgba(themeHighlightColor.r, themeHighlightColor.g, themeHighlightColor.b, 0.35)
                                       : (isSelected
                                          ? Qt.rgba(themeHighlightColor.r, themeHighlightColor.g, themeHighlightColor.b, 0.18)
                                          : Qt.rgba(themeTextColor.r, themeTextColor.g, themeTextColor.b, 0.05))

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Text {
                                        text: isCurrent ? "\u25B6" : (isNext ? qsTr("NEXT") : "")
                                        color: themeHighlightColor
                                        font.pixelSize: 11
                                    }
                                    Text {
                                        text: formatTrackPosition(trackNumber, discNumber)
                                        color: themeTextColor
                                        font.pixelSize: 11
                                        horizontalAlignment: Text.AlignRight
                                        Layout.preferredWidth: 42
                                    }
                                    ColumnLayout {
                                        id: queueTrackText
                                        Layout.fillWidth: true
                                        spacing: 1
                                        Text {
                                            id: queueTrackTitle
                                            text: title
                                            font.bold: isCurrent
                                            color: isCurrent ? themeHighlightColor : themeTextColor
                                            Layout.fillWidth: true
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            font.pixelSize: 13
                                        }
                                        Text {
                                            text: artist
                                            color: themeTextColor
                                            font.pixelSize: 11
                                            Layout.fillWidth: true
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            maximumLineCount: 1
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Text {
                                        text: formatDuration(duration)
                                        color: themeTextColor
                                        font.pixelSize: 11
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function(mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            queueTrackContextMenu.popup(mouse.x, mouse.y)
                                            return
                                        }
                                        queueListView.selectedTrackIndex = index
                                        queueListView.setFlowIndex(index)
                                        queueListView.trackSelectionPending = false
                                        QueueManager.playQueueOrderIndex(index)
                                    }
                                    // Long tap = right click (see the artist delegate).
                                    onPressAndHold: function(mouse) {
                                        queueTrackContextMenu.popup(mouse.x, mouse.y)
                                    }

                                    Menu {
                                        id: queueTrackContextMenu

                                        MenuItem {
                                            text: qsTr("Play Now")
                                            onTriggered: QueueManager.playQueueOrderIndex(index)
                                        }
                                        MenuItem {
                                            text: qsTr("Play Next")
                                            enabled: !isCurrent
                                            onTriggered: QueueManager.setNextTrack(queueIndex)
                                        }
                                        MenuItem {
                                            text: qsTr("Remove from Queue")
                                            onTriggered: QueueManager.removeFromQueue(queueIndex)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Item {
                    id: selectedTrackCoverOverlay
                    property Item coverDelegate: queueTrackFlow.currentItem
                    z: 10
                    visible: coverFlow.state === "queueView" && coverDelegate !== null && queueListView.tracks.length > 0
                    x: queueTrackFlow.x + (coverDelegate ? coverDelegate.x : 0)
                    y: queueTrackFlow.y + (coverDelegate ? coverDelegate.y : 0)
                    width: coverDelegate ? coverDelegate.width : 0
                    height: coverDelegate ? coverDelegate.height : 0
                    scale: coverDelegate ? coverDelegate.scale : 1
                    opacity: coverDelegate ? coverDelegate.opacity : 1

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: 5
                        color: Qt.rgba(themeViewBackgroundColor.r, themeViewBackgroundColor.g, themeViewBackgroundColor.b, 0.75)
                        border.width: 2
                        border.color: themeHighlightColor
                        clip: true

                        Image {
                            anchors.fill: parent
                            anchors.margins: 2
                            source: (queueListView.tracks[queueTrackFlow.currentIndex] &&
                                     queueListView.tracks[queueTrackFlow.currentIndex].coverArtPath) || ""
                            fillMode: Image.PreserveAspectCrop
                        }
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            text: (queueListView.tracks[queueTrackFlow.currentIndex] &&
                                   (queueListView.tracks[queueTrackFlow.currentIndex].title ||
                                    queueListView.tracks[queueTrackFlow.currentIndex].album)) || ""
                            color: themeTextColor
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            horizontalAlignment: Text.AlignHCenter
                            visible: !(queueListView.tracks[queueTrackFlow.currentIndex] &&
                                       queueListView.tracks[queueTrackFlow.currentIndex].coverArtPath)
                        }
                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 8
                        width: Math.max(20, overlayTrackPositionLabel.implicitWidth + 10)
                        height: 20
                        radius: 10
                        color: Qt.rgba(0, 0, 0, 0.65)
                        Text {
                            id: overlayTrackPositionLabel
                            anchors.centerIn: parent
                            text: (queueTrackFlow.currentIndex + 1) + ""
                            color: themeTextColor
                            font.pixelSize: 11
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: typeof qQueueModel !== "undefined" && qQueueModel !== null && qQueueModel.count === 0
                    text: qsTr("Queue is empty — play an album or add tracks")
                    color: themeTextColor
                    opacity: 0.6
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            // === PLAYLISTS VIEW ===
            Item {
                id: playlistListView
                anchors.fill: parent
                z: 2
                visible: false

                Rectangle {
                    anchors.fill: parent
                    color: themeViewBackgroundColor
                }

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
                            height: Math.max(60, playlistNameLabel.implicitHeight + 20)
                            color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 10

                                Text {
                                    id: playlistNameLabel
                                    text: model.name
                                    font.bold: true
                                    color: themeTextColor
                                    Layout.fillWidth: true
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    maximumLineCount: 2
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
                                    playlistTracksDialog.playlistTracks =
                                            playlistManager.getPlaylistTracks(model.playlistId)
                                    playlistTracksDialog.open()
                                }
                            }
                        }
                        ScrollBar.vertical: ScrollBar { }

                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 40
                            visible: qPlaylistModel.count === 0
                            text: qsTr("No playlists yet. Save the current queue or create a playlist.")
                            color: themeTextColor
                            opacity: 0.7
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            horizontalAlignment: Text.AlignHCenter
                        }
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
                    property int playlistId: -1
                    property string playlistName: ""
                    property var playlistTracks: []
                    title: playlistName ? qsTr("Playlist: %1").arg(playlistName) : qsTr("Playlist")
                    anchors.centerIn: parent
                    width: Math.min(600, parent.width - 40)
                    height: Math.min(500, parent.height - 40)
                    modal: true
                    standardButtons: Dialog.Close

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 10

                        Label {
                            text: playlistTracksDialog.playlistName ? qsTr("Tracks in %1").arg(playlistTracksDialog.playlistName) : qsTr("Tracks")
                            font.bold: true
                            color: themeTextColor
                            Layout.fillWidth: true
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        }

                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: playlistTracksDialog.playlistTracks
                            delegate: Rectangle {
                                required property var modelData
                                width: ListView.view.width
                                height: Math.max(40, playlistTrackText.implicitHeight + 20)
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    ColumnLayout {
                                        id: playlistTrackText
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.title || ""
                                            color: themeTextColor
                                            Layout.fillWidth: true
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: modelData.artist || ""
                                            color: themeTextColor
                                            font.pixelSize: 12
                                            Layout.fillWidth: true
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                        }
                                    }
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

            // === SETTINGS VIEW ===
            SettingsView {
                id: settingsView
                anchors.fill: parent
                z: 2
                visible: false
                visualizerSettings: visualizerView.settings
                onClosed: coverFlow.state = "libraryView"
            }

            // === ALBUM DETAIL VIEW (TRACK LIST) ===
            Item {
                id: albumDetailView
                anchors.fill: parent
                z: 2
                visible: false

                property var selectedAlbum: null

                // Header: back, cover, album info, play
                RowLayout {
                    id: albumDetailHeader
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 8
                    spacing: 12

                    Kirigami.ActionToolBar {
                        Layout.preferredWidth: 120
                        actions: [
                            Kirigami.Action {
                                icon.name: "go-previous"
                                text: qsTr("Back")
                                onTriggered: {
                                    coverFlow.state = "libraryView"
                                    albumDetailView.selectedAlbum = null
                                }
                            }
                        ]
                    }

                    Rectangle {
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 64
                        radius: 4
                        color: themeViewBackgroundColor
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: albumDetailView.selectedAlbum ? (albumDetailView.selectedAlbum.coverArtPath || "") : ""
                            fillMode: Image.PreserveAspectCrop
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: albumDetailView.selectedAlbum ? (albumDetailView.selectedAlbum.name || "") : ""
                            font.pixelSize: 18 * fontScale; font.bold: true
                            color: themeTextColor
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Text {
                            text: albumDetailView.selectedAlbum ? (albumDetailView.selectedAlbum.artist || "") : ""
                            font.pixelSize: 13 * fontScale
                            color: themeTextColor
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    Button {
                        icon.name: "media-playback-start"
                        text: qsTr("Play")
                        onClicked: {
                            if (albumDetailView.selectedAlbum)
                                playAlbumFromLibrary(albumDetailView.selectedAlbum.name,
                                                     albumDetailView.selectedAlbum.artist,
                                                     albumDetailView.selectedAlbum.coverArtPath,
                                                     albumDetailView.selectedAlbum.musicBrainzAlbumId,
                                                     albumDetailView.selectedAlbum.year)
                        }
                    }
                }

                // Track list for the selected album
                ListView {
                    id: albumTrackList
                    anchors.top: albumDetailHeader.bottom
                    anchors.topMargin: 4
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    clip: true
                    model: trackModel

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: Math.max(60, albumTrackTextColumn.implicitHeight + 20)
                        color: index % 2 === 0 ? themeViewBackgroundColor : themeAlternateBackgroundColor

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 10

                            Text {
                                text: formatTrackPosition(model.trackNumber, model.discNumber)
                                color: themeTextColor
                                font.pixelSize: 12
                                horizontalAlignment: Text.AlignRight
                                Layout.preferredWidth: 42
                            }

                            Rectangle {
                                Layout.preferredWidth: 48
                                Layout.preferredHeight: 48
                                radius: 4
                                color: themeViewBackgroundColor
                                clip: true
                                Image { anchors.fill: parent; source: model.coverArtPath; fillMode: Image.PreserveAspectCrop }
                            }

                            ColumnLayout {
                                id: albumTrackTextColumn
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    text: model.title
                                    font.pixelSize: 14
                                    font.bold: true
                                    color: themeTextColor
                                    Layout.fillWidth: true
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                                Text {
                                    text: model.artist
                                    font.pixelSize: 12
                                    color: themeTextColor
                                    Layout.fillWidth: true
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                            }

                            Text {
                                text: formatDuration(model.duration)
                                color: themeTextColor
                                font.pixelSize: 12
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    trackContextMenu.popup()
                                } else {
                                    QueueManager.playNow(model.playbackUrl, {
                                        title: model.title,
                                        artist: model.artist,
                                        album: model.album,
                                        coverArtPath: model.coverArtPath,
                                        duration: model.duration,
                                        filePath: model.filePath,
                                        trackId: model.trackId
                                    })
                                }
                            }
                            // Long tap = right click (see the artist delegate).
                            onPressAndHold: function(mouse) {
                                trackContextMenu.popup(mouse.x, mouse.y)
                            }

                            Menu {
                                id: trackContextMenu

                                MenuItem {
                                    text: qsTr("Play Now")
                                    onTriggered: QueueManager.playNow(model.playbackUrl, {
                                        title: model.title,
                                        artist: model.artist,
                                        album: model.album,
                                        coverArtPath: model.coverArtPath,
                                        duration: model.duration,
                                        filePath: model.filePath,
                                        trackId: model.trackId
                                    })
                                }
                                MenuItem {
                                    text: qsTr("Add to Queue")
                                    onTriggered: QueueManager.addToQueue(model.playbackUrl, {
                                        title: model.title,
                                        artist: model.artist,
                                        album: model.album,
                                        coverArtPath: model.coverArtPath,
                                        duration: model.duration,
                                        filePath: model.filePath,
                                        trackId: model.trackId
                                    })
                                }
                                MenuItem {
                                    text: qsTr("View Artist")
                                    onTriggered: {
                                        coverFlow.libraryFilter = ""
                                        albumModel.setArtistFilter(model.artist)
                                        coverFlow.viewMode = "grid"
                                    }
                                }
                            }
                        }
                    }

                    ScrollBar.vertical: ScrollBar { }
                }
            }

            // Connections for coverFlow state/mode changes
            Connections {
                target: coverFlow
                function onStateChanged(newState) {
                    console.log("coverFlow.state changed to:", newState);
                    if (newState === "libraryView") {
                        coverFlow.refreshLibraryModeData()
                    } else if (newState === "albumDetailView") {
                        console.log("albumDetailView activated, selectedAlbum:", albumDetailView.selectedAlbum);
                        if (albumDetailView.selectedAlbum) {
                            console.log("Calling setAlbumFilter with:", albumDetailView.selectedAlbum.name, albumDetailView.selectedAlbum.artist);
                            trackModel.setAlbumFilter(albumDetailView.selectedAlbum.name,
                                                      albumDetailView.selectedAlbum.artist,
                                                      albumDetailView.selectedAlbum.musicBrainzAlbumId,
                                                      albumDetailView.selectedAlbum.year)
                        }
                    }
                }
                // Mode switches inside the library view don't change coverFlow.state,
                // so refresh the data backing the newly selected mode here too.
                function onViewModeChanged() {
                    if (coverFlow.state === "libraryView") {
                        coverFlow.refreshLibraryModeData()
                    }
                }
            }
        }
    }
}