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

    property string pageName: "nowplaying"

    title: i18n("Now Playing")

    Component.onCompleted: {
        if (root.engine) {
            root.engine.visualizer.active = true;
        }
    }
    Component.onDestruction: {
        if (root.engine) {
            root.engine.visualizer.active = false;
        }
    }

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

            // Real-time spectrum, fed by QAudioBufferOutput from the engine and
            // tinted with the accent color extracted from the album art.
            Canvas {
                id: spectrum

                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 4
                visible: root.engine && root.engine.hasCurrent
                antialiasing: true

                readonly property color accentColor: root.engine && root.engine.artworkAccentColor.isValid
                    ? root.engine.artworkAccentColor : Kirigami.Theme.highlightColor
                onAccentColorChanged: requestPaint()

                onPaint: {
                    const ctx = getContext("2d");
                    ctx.clearRect(0, 0, width, height);
                    if (!root.engine) {
                        return;
                    }
                    const values = root.engine.visualizer.bands;
                    const count = values.length;
                    if (count === 0) {
                        return;
                    }
                    const gradient = ctx.createLinearGradient(0, 0, 0, height);
                    gradient.addColorStop(0, spectrum.accentColor);
                    gradient.addColorStop(1, Qt.darker(spectrum.accentColor, 1.4));
                    ctx.fillStyle = gradient;
                    const gap = 2;
                    const barWidth = Math.max(2, (width - gap * (count - 1)) / count);
                    for (let i = 0; i < count; i++) {
                        const v = Math.min(1, Math.max(0, values[i]));
                        const h = Math.max(2, v * (height - 2));
                        ctx.globalAlpha = 0.4 + 0.6 * v;
                        ctx.fillRect(i * (barWidth + gap), (height - h) / 2, barWidth, h);
                    }
                    ctx.globalAlpha = 1;
                }

                Connections {
                    target: root.engine ? root.engine.visualizer : null
                    function onBandsChanged() {
                        spectrum.requestPaint();
                    }
                }
            }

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
