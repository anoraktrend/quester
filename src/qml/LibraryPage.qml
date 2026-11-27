// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! The music library: a fast, scrollable list of all known tracks.
Kirigami.ScrollablePage {
    id: root

    required property PlaylistModel playlist
    required property AudioEngine engine
    property var appWindow

    title: i18n("Music Library")

    actions: [
        Kirigami.Action {
            text: i18n("Add Music Files…")
            icon.name: "list-add"
            enabled: root.appWindow !== null
            onTriggered: root.appWindow.showAddFilesDialog()
        },
        Kirigami.Action {
            text: i18n("Add Music Folder…")
            icon.name: "folder-open"
            enabled: root.appWindow !== null
            onTriggered: root.appWindow.showAddFolderDialog()
        },
        Kirigami.Action {
            text: i18n("Shuffle & Play")
            icon.name: "media-playlist-shuffle"
            enabled: root.playlist && root.playlist.count > 0
            onTriggered: root.appWindow.shuffleAll()
        }
    ]

    ListView {
        id: trackList

        model: root.playlist
        reuseItems: true

        delegate: QQC2.ItemDelegate {
            id: trackDelegate

            required property int index
            required property url coverUrl
            required property string title
            required property string artist
            required property string album
            required property string durationText

            readonly property bool isCurrent: root.engine !== null && index === root.engine.currentIndex

            width: ListView.view ? ListView.view.width : 0

            highlighted: trackDelegate.isCurrent
            onClicked: root.engine.play(trackDelegate.index)

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: contextMenu.popup()
            }

            QQC2.Menu {
                id: contextMenu

                QQC2.MenuItem {
                    text: i18n("Play")
                    icon.name: "media-playback-start"
                    onTriggered: root.engine.play(trackDelegate.index)
                }
                QQC2.MenuItem {
                    text: i18n("Remove from Library")
                    icon.name: "list-remove"
                    onTriggered: root.playlist.removeRow(trackDelegate.index)
                }
            }

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                // Embedded cover art, falling back to a disc icon.
                Item {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium

                    Image {
                        id: coverImage

                        anchors.fill: parent
                        source: trackDelegate.coverUrl
                        visible: source.toString() !== "" && status !== Image.Error
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        sourceSize: Qt.size(Kirigami.Units.iconSizes.medium * 2, Kirigami.Units.iconSizes.medium * 2)
                    }
                    Kirigami.Icon {
                        anchors.fill: parent
                        source: "media-optical-audio"
                        visible: !coverImage.visible
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: trackDelegate.title
                        elide: Text.ElideRight
                        font.weight: trackDelegate.isCurrent ? Font.DemiBold : Font.Normal
                        color: trackDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        text: trackDelegate.artist + " — " + trackDelegate.album
                        elide: Text.ElideRight
                        color: trackDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.disabledTextColor
                        opacity: trackDelegate.isCurrent ? 0.9 : 1
                    }
                }

                QQC2.Label {
                    text: trackDelegate.durationText
                    color: trackDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.disabledTextColor
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: trackList.count === 0
            icon.name: "audio-x-generic"
            text: root.playlist && root.playlist.scanning ? i18n("Scanning your music library…") : i18n("No music in your library")
            explanation: root.playlist && root.playlist.scanning
                ? i18n("Reading metadata from your music folders. This may take a moment.")
                : i18n("Add some music to get started.")

            helpfulAction: Kirigami.Action {
                text: i18n("Add Music Folder…")
                icon.name: "folder-open"
                visible: root.playlist && !root.playlist.scanning
                onTriggered: root.appWindow.showAddFolderDialog()
            }
        }
    }
}
