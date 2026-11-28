// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root

    readonly property string audioNameFilter: i18n("Audio files (*.mp3 *.flac *.ogg *.opus *.wav *.m4a)")

    title: audioEngine.hasCurrent
        ? i18nc("%1 is the title of the current track", "%1 — Quester 2", audioEngine.title)
        : i18n("Quester 2")
    width: Kirigami.Units.gridUnit * 40
    height: Kirigami.Units.gridUnit * 27
    minimumWidth: Kirigami.Units.gridUnit * 25
    minimumHeight: Kirigami.Units.gridUnit * 17

    // ----------------------------------------------------------------- API

    function formatTime(durationMs) {
        const totalSeconds = Math.max(0, Math.floor(durationMs / 1000));
        const seconds = totalSeconds % 60;
        const minutes = Math.floor(totalSeconds / 60) % 60;
        const hours = Math.floor(totalSeconds / 3600);
        if (hours > 0) {
            return hours + ":" + String(minutes).padStart(2, "0") + ":" + String(seconds).padStart(2, "0");
        }
        return minutes + ":" + String(seconds).padStart(2, "0");
    }

    function showLibrary() {
        while (pageStack.depth > 1) {
            pageStack.pop();
        }
        coverFlow.state = "libraryView"
    }

    function showNowPlaying() {
        if (pageStack.currentItem && pageStack.currentItem.pageName === "nowplaying") {
            return;
        }
        pageStack.push(nowPlayingPageComponent);
    }

    function showArtists() {
        showLibrary();
        if (pageStack.currentItem.pageName !== "artists") {
            pageStack.push(artistsViewComponent);
        }
    }

    function showAlbums(artist) {
        showLibrary();
        albumsModel.artist = artist || "";
        if (pageStack.currentItem.pageName !== "albums") {
            pageStack.push(albumsViewComponent);
        }
    }

    function openAlbumsForArtist(artist) {
        showAlbums(artist);
    }

    function openAlbum(albumArtist, albumName) {
        pageStack.push(albumPageComponent, { artist: albumArtist, album: albumName });
    }

    function shuffleAll() {
        if (playlistModel.count === 0) {
            return;
        }
        audioEngine.shuffling = true;
        audioEngine.play(Math.floor(Math.random() * playlistModel.count));
    }

    function showAddFilesDialog() {
        fileDialog.open();
    }

    function showAddFolderDialog() {
        folderDialog.open();
    }

    function openFiles(urls) {
        playlistModel.addFiles(urls);
        if (urls.length > 0) {
            audioEngine.play(playlistModel.count - urls.length);
        }
    }

    function playFile(path) {
        playlistModel.addFiles([QUrl.fromLocalFile(path)]);
        audioEngine.play(playlistModel.count - 1);
    }

    function addToQueue(row) {
        // For now, just play - queue management can be expanded
        audioEngine.play(row);
    }

    function addToQueueFromPath(path) {
        playlistModel.addFiles([QUrl.fromLocalFile(path)]);
    }

    function playAlbum(artist, album) {
        // Find first track of album and play
        for (let i = 0; i < playlistModel.count; i++) {
            const track = playlistModel.get(i);
            if (track.artist === artist && track.album === album) {
                audioEngine.play(i);
                break;
            }
        }
    }

    function addAlbumToQueue(artist, album) {
        // Add all tracks from album
        for (let i = 0; i < playlistModel.count; i++) {
            const track = playlistModel.get(i);
            if (track.artist === artist && track.album === album) {
                // Could add to a separate queue model
            }
        }
    }

    function addAlbumsToQueue(albumKeys) {
        // Add multiple albums to queue
    }

    function moveToQueueTop(row) {
        // Move track to top of queue
    }

    function showAlbumsForArtist(artist) {
        showAlbums(artist);
    }

    function fetchArtistImage(artistName, callback) {
        // Use Last.fm or MusicBrainz API to fetch artist image
        // For now, return empty
        callback("");
    }

    function genieExpand() {
        for (let i = 0; i < pageStack.depth; ++i) {
            const item = pageStack.get(i);
            if (item && item.pageName === "nowplaying") {
                item.expanded = true;
                break;
            }
        }
    }

    // -------------------------------------------------------------- Backend

    PlaylistModel {
        id: playlistModel
    }

    AudioEngine {
        id: audioEngine
        playlist: playlistModel
    }

    ArtistsModel {
        id: artistsModel
        sourceModel: playlistModel
    }

    AlbumsModel {
        id: albumsModel
        sourceModel: playlistModel
    }

    Component {
        id: nowPlayingPageComponent

        NowPlayingPage {
            engine: audioEngine
            pageStack: pageStack
        }
    }

    Component {
        id: artistsViewComponent

        ArtistsView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: albumsViewComponent

        AlbumsView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: albumsPageComponent

        AlbumPage {
            playlist: playlistModel
            engine: audioEngine
        }
    }

    Component {
        id: queueViewComponent

        QueueView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: visualizerViewComponent

        VisualizerView {
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: wrappedViewComponent

        WrappedView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: browserViewComponent

        BrowserView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: coverFlowViewComponent

        CoverFlowView {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    Component {
        id: gridViewModeComponent

        GridViewMode {
            playlist: playlistModel
            engine: audioEngine
            appWindow: root
        }
    }

    // ------------------------------------------------------------------ UI

    globalDrawer: Kirigami.GlobalDrawer {
        title: i18n("Quester 2")
        titleIcon: "audio-x-generic"
        isMenu: false

        actions: [
            Kirigami.Action {
                text: i18n("Music Library")
                icon.name: "folder-music"
                checked: pageStack.depth === 1 && pageStack.currentItem && pageStack.currentItem.pageName === "library"
                onTriggered: root.showLibrary()
            },
            Kirigami.Action {
                text: i18n("Artists")
                icon.name: "view-media-artist"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "artists"
                onTriggered: root.showArtists()
            },
            Kirigami.Action {
                text: i18n("Albums")
                icon.name: "media-album-track"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "albums"
                onTriggered: root.showAlbums("")
            },
            Kirigami.Action {
                text: i18n("Queue")
                icon.name: "view-media-playlist"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "queue"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "queue") {
                        pageStack.push(queueViewComponent);
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Visualizer")
                icon.name: "applications-multimedia"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "visualizer"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "visualizer") {
                        pageStack.push(visualizerViewComponent);
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Wrapped")
                icon.name: "view-statistics"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "wrapped"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "wrapped") {
                        pageStack.push(wrappedViewComponent);
                    }
                }
            },
            Kirigami.Action {
                text: i18n("File Browser")
                icon.name: "folder"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "browser"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "browser") {
                        pageStack.push(browserViewComponent);
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Cover Flow")
                icon.name: "view-coverflow"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "coverflow"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "coverflow") {
                        pageStack.push(coverFlowViewComponent);
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Grid View")
                icon.name: "view-list-icons"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "grid"
                onTriggered: {
                    if (pageStack.currentItem.pageName !== "grid") {
                        pageStack.push(gridViewModeComponent);
                    }
                }
            },
            Kirigami.ActionSeparator { },
            Kirigami.Action {
                text: i18n("Add Music Files…")
                icon.name: "list-add"
                onTriggered: root.showAddFilesDialog()
            },
            Kirigami.Action {
                text: i18n("Add Music Folder…")
                icon.name: "folder-open"
                onTriggered: root.showAddFolderDialog()
            },
            Kirigami.Action {
                text: i18n("Shuffle & Play")
                icon.name: "media-playlist-shuffle"
                enabled: playlistModel.count > 0
                onTriggered: root.shuffleAll()
            },
            Kirigami.Action {
                text: i18n("Settings")
                icon.name: "configure"
                onTriggered: settingsWindow.show()
            }
        ]
    }

    pageStack.initialPage: LibraryPage {
        playlist: playlistModel
        engine: audioEngine
        appWindow: root
    }

    Dialogs.FolderDialog {
        id: folderDialog

        title: i18n("Choose a Music Folder")
        onAccepted: playlistModel.addFolder(selectedFolder)
    }

    Dialogs.FileDialog {
        id: fileDialog

        title: i18n("Choose Audio Files")
        fileMode: Dialogs.FileDialog.OpenFiles
        nameFilters: [root.audioNameFilter, i18n("All files (*)")]
        onAccepted: playlistModel.addFiles(selectedFiles)
    }

    // Settings window
    Kirigami.SettingsWindow {
        id: settingsWindow

        title: i18n("Settings")

        // General settings page
        Kirigami.SettingsPage {
            title: i18n("General")

            Kirigami.FormLayout {
                Kirigami.SettingsAction {
                    key: "scan-on-startup"
                    label: i18n("Scan music folder on startup")
                    propertyName: "checked"
                    component: QQC2.CheckBox {}
                }

                Kirigami.SettingsAction {
                    key: "auto-play"
                    label: i18n("Auto-play on startup")
                    propertyName: "checked"
                    component: QQC2.CheckBox {}
                }
            }
        }

        // Audio settings page
        Kirigami.SettingsPage {
            title: i18n("Audio")

            Kirigami.FormLayout {
                Kirigami.SettingsAction {
                    key: "crossfade"
                    label: i18n("Crossfade duration (seconds)")
                    propertyName: "value"
                    component: QQC2.SpinBox {
                        from: 0
                        to: 10
                    }
                }

                Kirigami.SettingsAction {
                    key: "replay-gain"
                    label: i18n("Use ReplayGain")
                    propertyName: "checked"
                    component: QQC2.CheckBox {}
                }
            }
        }

        // Visualizer settings page
        Kirigami.SettingsPage {
            title: i18n("Visualizer")

            Kirigami.FormLayout {
                Kirigami.SettingsAction {
                    key: "visualizer-style"
                    label: i18n("Visualizer Style")
                    propertyName: "currentIndex"
                    component: QQC2.ComboBox {
                        model: [i18n("Bars"), i18n("Wave Circle")]
                    }
                }

                Kirigami.SettingsAction {
                    key: "visualizer-bar-size"
                    label: i18n("Bar Size")
                    propertyName: "value"
                    component: QQC2.SpinBox {
                        from: 2
                        to: 50
                    }
                }

                Kirigami.SettingsAction {
                    key: "visualizer-bar-gap"
                    label: i18n("Bar Gap")
                    propertyName: "value"
                    component: QQC2.SpinBox {
                        from: 0
                        to: 20
                    }
                }
            }
        }

        // Appearance settings page
        Kirigami.SettingsPage {
            title: i18n("Appearance")

            Kirigami.FormLayout {
                Kirigami.SettingsAction {
                    key: "theme"
                    label: i18n("Theme")
                    propertyName: "currentIndex"
                    component: QQC2.ComboBox {
                        model: [i18n("System"), i18n("Light"), i18n("Dark")]
                    }
                }

                Kirigami.SettingsAction {
                    key: "show-album-art"
                    label: i18n("Show album art in lists")
                    propertyName: "checked"
                    component: QQC2.CheckBox {}
                }
            }
        }
    }

    // ------------------------------------------------- Now Playing footer bar

    footer: QQC2.Control {
        padding: Kirigami.Units.smallSpacing

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            // iPod-style album art with reflection; slides only on album change.
            CoverCarousel {
                id: footerCarousel

                queue: playlistModel
                currentIndex: audioEngine.currentIndex
                engine: audioEngine
                size: Kirigami.Units.iconSizes.large
            }

            // Track title and artist.
            ColumnLayout {
                Layout.maximumWidth: Kirigami.Units.gridUnit * 10
                spacing: 0

                QQC2.Label {
                    Layout.fillWidth: true
                    text: audioEngine.hasCurrent ? audioEngine.title : i18n("Nothing playing")
                    elide: Text.ElideRight
                    font.weight: Font.DemiBold
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: audioEngine.hasCurrent
                    text: audioEngine.artist
                    elide: Text.ElideRight
                    color: Kirigami.Theme.disabledTextColor
                }
            }

            // Transport controls.
            RowLayout {
                spacing: 0

                QQC2.ToolButton {
                    id: shuffleButton

                    checkable: true
                    icon.name: "media-playlist-shuffle"
                    onCheckedChanged: audioEngine.shuffling = checked
                    Component.onCompleted: checked = audioEngine.shuffling
                    QQC2.ToolTip.text: i18n("Shuffle")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                    Connections {
                        target: audioEngine
                        function onShufflingChanged() {
                            shuffleButton.checked = audioEngine.shuffling;
                        }
                    }
                }
                QQC2.ToolButton {
                    icon.name: "media-skip-backward"
                    enabled: audioEngine.hasCurrent
                    onClicked: audioEngine.previous()
                    QQC2.ToolTip.text: i18n("Previous Track")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                QQC2.ToolButton {
                    icon.name: audioEngine.state === AudioEngine.Playing ? "media-playback-pause" : "media-playback-start"
                    enabled: audioEngine.hasCurrent || playlistModel.count > 0
                    onClicked: audioEngine.playPause()
                    QQC2.ToolTip.text: audioEngine.state === AudioEngine.Playing ? i18n("Pause") : i18n("Play")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                QQC2.ToolButton {
                    icon.name: "media-playback-stop"
                    enabled: audioEngine.state !== AudioEngine.Stopped
                    onClicked: audioEngine.stop()
                    QQC2.ToolTip.text: i18n("Stop")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                QQC2.ToolButton {
                    icon.name: audioEngine.repeatMode === AudioEngine.One ? "media-playlist-repeat-song" : "media-playlist-repeat"
                    opacity: audioEngine.repeatMode === AudioEngine.None ? 0.55 : 1
                    onClicked: {
                        if (audioEngine.repeatMode === AudioEngine.None) {
                            audioEngine.repeatMode = AudioEngine.All;
                        } else if (audioEngine.repeatMode === AudioEngine.All) {
                            audioEngine.repeatMode = AudioEngine.One;
                        } else {
                            audioEngine.repeatMode = AudioEngine.None;
                        }
                    }
                    QQC2.ToolTip.text: audioEngine.repeatMode === AudioEngine.None ? i18n("Repeat: Off")
                                  : audioEngine.repeatMode === AudioEngine.All ? i18n("Repeat: All")
                                  : i18n("Repeat: One Track")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
            }

            // Seek slider with elapsed / remaining time.
            QQC2.Label {
                text: root.formatTime(audioEngine.position)
                color: Kirigami.Theme.disabledTextColor
            }
            QQC2.Slider {
                id: seekSlider

                Layout.fillWidth: true
                from: 0
                to: Math.max(audioEngine.duration, 1)
                enabled: audioEngine.hasCurrent
                onMoved: audioEngine.seek(value)
                Component.onCompleted: value = audioEngine.position

                Connections {
                    target: audioEngine
                    function onPositionChanged() {
                        if (!seekSlider.pressed) {
                            seekSlider.value = audioEngine.position;
                        }
                    }
                }
            }
            QQC2.Label {
                text: audioEngine.duration > 0 ? "-" + root.formatTime(audioEngine.duration - audioEngine.position) : "--:--"
                color: Kirigami.Theme.disabledTextColor
            }

            // Volume.
            QQC2.ToolButton {
                icon.name: audioEngine.muted || audioEngine.volume === 0 ? "audio-volume-muted" : "audio-volume-high"
                onClicked: audioEngine.muted = !audioEngine.muted
                QQC2.ToolTip.text: audioEngine.muted ? i18n("Unmute") : i18n("Mute")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
            QQC2.Slider {
                id: volumeSlider

                Layout.preferredWidth: Kirigami.Units.gridUnit * 6
                from: 0
                to: 1
                stepSize: 0.01
                onMoved: audioEngine.volume = value
                Component.onCompleted: value = audioEngine.volume
                QQC2.ToolTip.text: Math.round(value * 100) + "%"
                QQC2.ToolTip.visible: pressed

                Connections {
                    target: audioEngine
                    function onVolumeChanged() {
                        if (!volumeSlider.pressed) {
                            volumeSlider.value = audioEngine.volume;
                        }
                    }
                }
            }
        }

        background: Rectangle {
            color: Kirigami.Theme.alternateBackgroundColor
        }
    }

    // Global keyboard navigation.
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            root.showLibrary();
            if (pageStack.currentItem && pageStack.currentItem.focusSearch) {
                pageStack.currentItem.focusSearch();
            }
        }
    }
    Shortcut {
        sequence: "Space"
        onActivated: {
            const focusItem = root.activeFocusItem;
            if (focusItem && (focusItem instanceof TextInput || focusItem instanceof TextEdit
                              || focusItem instanceof QQC2.AbstractButton)) {
                return; // let text fields and focused buttons handle Space
            }
            audioEngine.playPause();
        }
    }
    Shortcut {
        sequence: "Ctrl+Q"
        onActivated: Qt.quit()
    }
    Shortcut {
        sequence: "Ctrl+M"
        onActivated: {
            if (pageStack.currentItem.pageName === "visualizer") {
                pageStack.pop();
            } else {
                pageStack.push(visualizerViewComponent);
            }
        }
    }

    Component.onCompleted: {
        // Restore the last session first so saved tracks come before freshly
        // scanned ones, then pick up anything new in the music folder.
        audioEngine.restoreState();
        playlistModel.scanDefaultMusicLocation();
    }
}