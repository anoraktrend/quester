// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Full-size view of the current track: cover art and metadata.
//! Click the cover art to "Genie" expand into a full-screen immersive view.
Kirigami.Page {
    id: root

    required property AudioEngine engine
    required property Kirigami.PageStack pageStack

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

    // State for Genie expansion
    property bool expanded: false
    property real expandProgress: 0 // 0 = normal, 1 = fully expanded

    // Track the cover's geometry for the Genie animation
    property real coverStartX: 0
    property real coverStartY: 0
    property real coverStartWidth: 0
    property real coverStartHeight: 0

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: expanded ? 0 : Kirigami.Units.largeSpacing
        spacing: expanded ? 0 : Kirigami.Units.largeSpacing

        Item {
            id: coverArea

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: expanded ? 0 : Kirigami.Units.gridUnit * 12

            // The large cover art with Genie animation
            Image {
                id: largeCover

                anchors.centerIn: parent
                width: Math.min(coverArea.width, coverArea.height) * (expanded ? 0.95 : 1.0)
                height: width
                source: root.engine && root.engine.hasCurrent ? root.engine.currentCover : ""
                visible: source.toString() !== "" && status !== Image.Error
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                clip: true

                Behavior on width {
                    SpringAnimation { spring: 2; damping: 0.8 }
                }
                Behavior on height {
                    SpringAnimation { spring: 2; damping: 0.8 }
                }
                Behavior on x {
                    SpringAnimation { spring: 2; damping: 0.8 }
                }
                Behavior on y {
                    SpringAnimation { spring: 2; damping: 0.8 }
                }

                // Genie expansion: when expanded, fill the entire viewport
                x: expanded ? (parent.width - width) / 2 : 0
                y: expanded ? (parent.height - height) / 2 : 0

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        if (!expanded && root.engine) {
                            // Capture start geometry for Genie animation
                            coverStartX = largeCover.x;
                            coverStartY = largeCover.y;
                            coverStartWidth = largeCover.width;
                            coverStartHeight = largeCover.height;
                            expanded = true;
                            root.engine.visualizer.active = true;
                        } else if (expanded) {
                            expanded = false;
                        }
                    }
                }

                // Full-screen backdrop when expanded
                Rectangle {
                    anchors.fill: parent
                    color: Qt.rgba(0, 0, 0, expanded ? 0.85 : 0)
                    visible: expanded
                    Behavior on opacity { NumberAnimation { duration: 300 } }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { expanded = false; }
                    }
                }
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
            id: infoLayout
            Layout.fillWidth: true
            visible: !expanded
            spacing: Kirigami.Units.smallSpacing
            opacity: expanded ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 200 } }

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

    // Full-screen expanded visualizer overlay
    Canvas {
        id: expandedSpectrum

        anchors.fill: parent
        visible: expanded && root.engine && root.engine.hasCurrent
        antialiasing: true
        opacity: expanded ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 300 } }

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
            // Circular visualizer for full-screen Genie mode
            const centerX = width / 2;
            const centerY = height / 2;
            const maxRadius = Math.min(width, height) * 0.35;
            const gap = 2;
            const barWidth = Math.max(4, (maxRadius * 2 - gap * (count - 1)) / count);

            const gradient = ctx.createLinearGradient(0, 0, 0, height);
            gradient.addColorStop(0, spectrum.accentColor);
            gradient.addColorStop(1, Qt.darker(spectrum.accentColor, 1.6));
            ctx.fillStyle = gradient;

            for (let i = 0; i < count; i++) {
                const v = Math.min(1, Math.max(0, values[i]));
                const barHeight = Math.max(4, v * maxRadius);
                const angle = (i / count) * Math.PI * 2;
                const x = centerX + Math.cos(angle - Math.PI/2) * (maxRadius - barHeight/2);
                const y = centerY + Math.sin(angle - Math.PI/2) * (maxRadius - barHeight/2);

                ctx.save();
                ctx.translate(x, y);
                ctx.rotate(angle);
                ctx.globalAlpha = 0.5 + 0.5 * v;
                ctx.fillRect(-barWidth/2, -barHeight/2, barWidth, barHeight);
                ctx.restore();
            }
        }

        Connections {
            target: root.engine ? root.engine.visualizer : null
            function onBandsChanged() {
                expandedSpectrum.requestPaint();
            }
        }
    }

    // Expanded track info overlay
    Column {
        id: expandedInfo
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Kirigami.Units.gridUnit * 4
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: Kirigami.Units.smallSpacing
        visible: expanded && root.engine && root.engine.hasCurrent
        opacity: expanded ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 300 } }

        Kirigami.Heading {
            anchors.horizontalCenter: parent.horizontalCenter
            level: 1
            text: root.engine.title
            color: "white"
        }
        QQC2.Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.engine.artist
            color: Qt.rgba(255, 255, 255, 0.8)
        }
        QQC2.Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.engine.album
            color: Qt.rgba(255, 255, 255, 0.6)
        }
    }

    // Close hint when expanded
    QQC2.Label {
        anchors.top: parent.top
        anchors.topMargin: Kirigami.Units.gridUnit * 2
        anchors.horizontalCenter: parent.horizontalCenter
        text: i18n("Click anywhere to close")
        color: Qt.rgba(255, 255, 255, expanded ? 0.6 : 0)
        visible: expanded
        Behavior on opacity { NumberAnimation { duration: 300 } }
    }
}