// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! File browser view for navigating music folders.
Kirigami.ScrollablePage {
    id: browserView

    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow

    title: i18n("File Browser")

    // Browser search bar
    Item {
        id: browserSearchBar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: 8
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        height: 44

        // Debounce timer for search
        Timer {
            id: searchDebounce
            interval: 300
            onTriggered: browserView.searchLibrary(browserSearchField.text)
        }

        Rectangle {
            anchors.fill: parent
            radius: 6
            color: Kirigami.Theme.viewBackgroundColor
            border.color: browserSearchField.activeFocus
                ? Kirigami.Theme.highlightColor
                : Qt.alpha(Kirigami.Theme.textColor, 0.2)
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 6
                spacing: 6

                // Magnifier icon
                Kirigami.Icon {
                    source: "system-search"
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.5)
                }

                QQC2.TextField {
                    id: browserSearchField
                    Layout.fillWidth: true
                    placeholderText: i18n("Search files and folders…")
                    color: Kirigami.Theme.textColor
                    font.pixelSize: 14
                    background: Item {} // transparent
                    leftPadding: 0
                    onTextChanged: searchDebounce.restart()
                }
            }
        }
    }

    ListView {
        id: browserList

        anchors.top: browserSearchBar.bottom
        anchors.topMargin: 8
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.smallSpacing
        clip: true

        model: browserView.folderModel
        reuseItems: true

        delegate: QQC2.ItemDelegate {
            id: browserDelegate

            required property string name
            required property string path
            required property bool isDir
            required property int index

            width: ListView.view ? ListView.view.width : 0
            padding: Kirigami.Units.smallSpacing

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Icon {
                    source: browserDelegate.isDir ? "folder" : "audio-x-generic"
                    color: browserDelegate.isDir ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: browserDelegate.name
                        elide: Text.ElideRight
                        font.weight: Font.Normal
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: !browserDelegate.isDir
                        text: browserDelegate.path
                        elide: Text.ElideLeft
                        color: Kirigami.Theme.disabledTextColor
                        font.pixelSize: 11
                    }
                }
            }

            onClicked: {
                if (browserDelegate.isDir) {
                    browserView.browsePath(browserDelegate.path);
                } else {
                    browserView.appWindow.playFile(browserDelegate.path);
                }
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: contextMenu.popup()
            }

            QQC2.Menu {
                id: contextMenu
                QQC2.MenuItem {
                    text: browserDelegate.isDir ? i18n("Browse") : i18n("Play")
                    icon.name: browserDelegate.isDir ? "go-next" : "media-playback-start"
                    onTriggered: browserDelegate.isDir
                        ? browserView.browsePath(browserDelegate.path)
                        : browserView.appWindow.playFile(browserDelegate.path)
                }
                QQC2.MenuItem {
                    text: i18n("Add to Queue")
                    icon.name: "list-add"
                    onTriggered: browserView.appWindow.addToQueueFromPath(browserDelegate.path);
                }
                QQC2.MenuItem {
                    text: i18n("Add Folder to Library")
                    icon.name: "list-add"
                    visible: browserDelegate.isDir
                    onTriggered: browserView.playlist.addFolder(QUrl.fromLocalFile(browserDelegate.path));
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: browserList.count === 0
            icon.name: "folder-open"
            text: i18n("No files or folders")
            explanation: i18n("Navigate to a folder or search for files.")
        }
    }
}