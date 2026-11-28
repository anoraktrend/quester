// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! The music library: searchable, sortable, and sectioned list of all tracks.
Kirigami.ScrollablePage {
    id: root

    property string pageName: "library"

    required property PlaylistModel playlist
    required property AudioEngine engine
    property var appWindow

    title: i18n("Music Library")

    function focusSearch() {
        searchField.forceActiveFocus();
    }

    LibraryFilterProxyModel {
        id: libraryProxy

        sourceModel: root.playlist
        sortMode: sortModeCombo.currentIndex
    }

    header: QQC2.Control {
        padding: Kirigami.Units.smallSpacing

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Kirigami.SearchField {
                id: searchField

                Layout.fillWidth: true
                placeholderText: i18n("Search title, artist, or album…")
                onTextChanged: libraryProxy.searchText = text
            }
            QQC2.Label {
                visible: libraryProxy.searchText.length > 0
                text: i18np("%1 result", "%1 results", libraryProxy.count)
                color: Kirigami.Theme.disabledTextColor
            }
            QQC2.ComboBox {
                id: sortModeCombo

                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                textRole: "text"
                model: [
                    { text: i18n("Library order") },
                    { text: i18n("Title") },
                    { text: i18n("Artist") },
                    { text: i18n("Album") },
                    { text: i18n("Duration") }
                ]
                onActivated: libraryProxy.sortMode = currentIndex
            }
        }
    }

    ListView {
        id: trackList

        model: libraryProxy
        reuseItems: true

        section.property: libraryProxy.sectionsEnabled ? "section" : ""
        section.criteria: ViewSection.FullString
        section.delegate: Kirigami.ListSectionHeader {
            required property string section

            label: section
            width: ListView.view ? ListView.view.width : 0
        }

        delegate: TrackDelegate {
            proxy: libraryProxy
            engine: root.engine
            playlist: root.playlist
            width: ListView.view ? ListView.view.width : 0
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: trackList.count === 0
            icon.name: "audio-x-generic"
            text: root.playlist && root.playlist.count > 0 ? i18n("No matches")
                : root.playlist && root.playlist.scanning ? i18n("Scanning your music library…")
                : i18n("No music in your library")
            explanation: root.playlist && root.playlist.count > 0
                ? i18n("Try a different search, or switch the sort mode.")
                : root.playlist && root.playlist.scanning
                    ? i18n("Reading metadata from your music folders. This may take a moment.")
                    : i18n("Add some music to get started.")

            helpfulAction: Kirigami.Action {
                text: root.playlist && root.playlist.count > 0 ? i18n("Clear Search") : i18n("Add Music Folder…")
                icon.name: root.playlist && root.playlist.count > 0 ? "edit-clear-all" : "folder-open"
                visible: root.playlist && (root.playlist.count > 0 || !root.playlist.scanning)
                onTriggered: {
                    if (root.playlist && root.playlist.count > 0) {
                        searchField.text = "";
                    } else {
                        root.appWindow.showAddFolderDialog();
                    }
                }
            }
        }
    }
}
