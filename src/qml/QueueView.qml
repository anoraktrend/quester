// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Queue view showing upcoming tracks with current track highlighted.
Kirigami.ScrollablePage {
    id: queueView

    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow

    title: i18n("Queue")

    ListView {
        id: queueList

        model: queueView.playlist
        reuseItems: true

        delegate: QQC2.ItemDelegate {
            id: queueDelegate

            required property int index
            required property url coverUrl
            required property string title
            required property string artist
            required property string album
            required property string durationText

            readonly property bool isCurrent: queueView.engine !== null && index === queueView.engine.currentIndex
            readonly property bool isNext: queueView.engine !== null && index === queueView.engine.currentIndex + 1

            width: ListView.view ? ListView.view.width : 0
            padding: Kirigami.Units.smallSpacing

            highlighted: queueDelegate.isCurrent
            onClicked: queueView.engine.play(queueDelegate.index)

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                // Track number / current indicator
                QQC2.Label {
                    text: queueDelegate.isCurrent ? "▶" : (queueDelegate.isNext ? "⏭" : String(queueDelegate.index + 1))
                    color: queueDelegate.isCurrent ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                    font.bold: queueDelegate.isCurrent
                    font.pixelSize: 14
                }

                // Embedded cover art
                Item {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium

                    Image {
                        id: queueCover
                        anchors.fill: parent
                        source: queueDelegate.coverUrl
                        visible: source.toString() !== "" && status !== Image.Error
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        sourceSize: Qt.size(Kirigami.Units.iconSizes.medium * 2, Kirigami.Units.iconSizes.medium * 2)
                    }
                    Kirigami.Icon {
                        anchors.fill: parent
                        source: "media-optical-audio"
                        visible: !queueCover.visible
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: queueDelegate.title
                        elide: Text.ElideRight
                        font.weight: queueDelegate.isCurrent ? Font.DemiBold : Font.Normal
                        color: queueDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: queueView.engine && queueView.engine.hasCurrent
                        text: queueDelegate.artist + " — " + queueDelegate.album
                        elide: Text.ElideRight
                        color: queueDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.disabledTextColor
                        opacity: queueDelegate.isCurrent ? 0.9 : 1
                    }
                }

                QQC2.Label {
                    text: queueDelegate.durationText
                    color: queueDelegate.isCurrent ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.disabledTextColor
                }
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: contextMenu.popup()
            }

            QQC2.Menu {
                id: contextMenu
                QQC2.MenuItem {
                    text: i18n("Play")
                    icon.name: "media-playback-start"
                    onTriggered: queueView.engine.play(queueDelegate.index)
                }
                QQC2.MenuItem {
                    text: i18n("Remove from Queue")
                    icon.name: "list-remove"
                    onTriggered: queueView.playlist.removeRow(queueDelegate.index)
                }
                QQC2.MenuItem {
                    text: i18n("Move to Top")
                    icon.name: "go-top"
                    onTriggered: queueView.appWindow.moveToQueueTop(queueDelegate.index)
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - (Kirigami.Units.largeSpacing * 4)
            visible: queueList.count === 0
            icon.name: "view-media-playlist"
            text: i18n("Queue is empty")
            explanation: i18n("Add tracks from the library to build your queue.")
        }
    }
}