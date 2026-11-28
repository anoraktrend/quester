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

    //! Formats a duration in milliseconds as "m:ss" or "h:mm:ss".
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
            pageStack.push(artistsPageComponent);
        }
    }

    function showAlbums(artist) {
        showLibrary();
        albumsModel.artist = artist || "";
        if (pageStack.currentItem.pageName !== "albums") {
            pageStack.push(albumsPageComponent);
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

    //! Opens the given audio files (command line, .desktop Exec, D-Bus).
    function openFiles(urls) {
        playlistModel.addFiles(urls);
        if (urls.length > 0) {
            audioEngine.play(playlistModel.count - urls.length);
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
        id: artistsPageComponent

        ArtistsPage {
            artists: artistsModel
            appWindow: root
        }
    }

    Component {
        id: albumsPageComponent

        AlbumsPage {
            albums: albumsModel
            appWindow: root
        }
    }

    Component {
        id: albumPageComponent

        AlbumPage {
            playlist: playlistModel
            engine: audioEngine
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
                text: i18n("Now Playing")
                icon.name: "media-playback-start"
                checked: pageStack.currentItem && pageStack.currentItem.pageName === "nowplaying"
                onTriggered: root.showNowPlaying()
            },
            Kirigami.Action {
                separator: true
            },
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

    Component.onCompleted: {
        // Restore the last session first so saved tracks come before freshly
        // scanned ones, then pick up anything new in the music folder.
        audioEngine.restoreState();
        playlistModel.scanDefaultMusicLocation();
    }
}
