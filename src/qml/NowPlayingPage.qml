// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Full-size view of the current track: cover art and metadata.
Kirigami.Page {
    id: root

    required property AudioEngine engine

    title: i18n("Now Playing")

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        Item {
            id: coverArea

            Layout.fillWidth: true
            Layout.fillHeight: true

            Image {
                id: largeCover

                anchors.centerIn: parent
                width: Math.min(coverArea.width, coverArea.height)
                height: width
                source: root.engine && root.engine.hasCurrent ? root.engine.currentCover : ""
                visible: source.toString() !== "" && status !== Image.Error
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
            }
            Kirigami.Icon {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.huge
                height: Kirigami.Units.iconSizes.huge
                source: "media-optical-audio"
                visible: root.engine && root.engine.hasCurrent && !largeCover.visible
            }
            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                visible: !root.engine || !root.engine.hasCurrent
                icon.name: "media-playback-start"
                text: i18n("Nothing is playing")
                explanation: i18n("Pick a track from the music library to start listening.")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                horizontalAlignment: Text.AlignHCenter
                text: root.engine && root.engine.hasCurrent ? root.engine.title : "—"
                elide: Text.ElideRight
            }
            QQC2.Label {
                Layout.fillWidth: true
                visible: root.engine && root.engine.hasCurrent
                horizontalAlignment: Text.AlignHCenter
                text: root.engine ? root.engine.artist : ""
                elide: Text.ElideRight
                color: Kirigami.Theme.disabledTextColor
            }
            QQC2.Label {
                Layout.fillWidth: true
                visible: root.engine && root.engine.hasCurrent
                horizontalAlignment: Text.AlignHCenter
                text: root.engine ? root.engine.album : ""
                elide: Text.ElideRight
                color: Kirigami.Theme.disabledTextColor
            }
        }
    }
}
