// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! One track row. Used by the library list and album pages; works with any
//! LibraryFilterProxyModel on top of the playlist model.
QQC2.ItemDelegate {
    id: trackDelegate

    required property int index
    required property url coverUrl
    required property string title
    required property string artist
    required property string album
    required property string durationText

    property LibraryFilterProxyModel proxy
    property AudioEngine engine
    property PlaylistModel playlist

    readonly property int sourceRow: proxy ? proxy.mapToSourceRow(index) : -1
    readonly property bool isCurrent: engine !== null && sourceRow >= 0 && sourceRow === engine.currentIndex

    width: ListView.view ? ListView.view.width : 0

    highlighted: trackDelegate.isCurrent
    onClicked: engine.play(trackDelegate.sourceRow)

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: contextMenu.popup()
    }

    QQC2.Menu {
        id: contextMenu

        QQC2.MenuItem {
            text: i18n("Play")
            icon.name: "media-playback-start"
            onTriggered: trackDelegate.engine.play(trackDelegate.sourceRow)
        }
        QQC2.MenuItem {
            text: i18n("Remove from Library")
            icon.name: "list-remove"
            onTriggered: trackDelegate.playlist.removeRow(trackDelegate.sourceRow)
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
