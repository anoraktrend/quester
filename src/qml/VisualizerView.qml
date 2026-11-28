// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Visualizer view with multiple styles (bars + wave circle) and album art background.
VisualizerView {
    id: visualizerView

    property AudioEngine engine
    property var appWindow

    anchors.fill: parent

    // Visualizer settings
    Settings {
        id: visualizerSettings

        property int visualizerMode: 0       // 0: bottom, 1: center, 2: top
        property int visualizerStyle: 0      // 0: Bars, 1: Wave Circle
        property int visualizerBarSize: 20
        property int visualizerBarGap: 2
        property real visualizerBarOpacity: 1.0
        property string visualizerGradient: "rainbow"

        category: "Quester2"
    }

    // Album art background with blur/saturation/brightness effects (MultiEffect)
    Image {
        id: bg
        anchors.fill: parent
        source: visualizerView.engine && visualizerView.engine.hasCurrent ? visualizerView.engine.currentCover : ""
        visible: false
        z: -1
        fillMode: Image.PreserveAspectFit
    }

    Image {
        id: vizBgSource
        anchors.fill: parent
        source: visualizerView.engine && visualizerView.engine.hasCurrent ? visualizerView.engine.currentCover : ""
        visible: false
        fillMode: Image.PreserveAspectCrop
    }

    // Blur + saturation + brightness effect (Quester 1 style)
    MultiEffect {
        anchors.fill: parent
        source: vizBgSource
        blurEnabled: true
        blurMax: 64
        blur: 1
        saturation: 0.8
        brightness: -0.5
        visible: true
        z: -1
    }

    MultiEffect {
        anchors.fill: parent
        source: bg
        brightness: -0.3
        visible: true
        z: 0
    }

    // Wave Circle Visualizer (Style 1)
    Canvas {
        id: circleCanvas
        anchors.fill: parent
        visible: visualizerSettings.visualizerStyle === 1 && visualizerView.engine && visualizerView.engine.hasCurrent
        z: 6
        antialiasing: true

        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();

            const centerX = width / 2;
            const centerY = height / 2;
            const baseRadius = Math.min(width, height) / 4;
            const numMagnitudes = visualizerView.engine ? visualizerView.engine.visualizer.bands.length : 0;
            const colors = visualizerView.engine ? visualizerView.engine.visualizer.barColors : [];

            if (numMagnitudes === 0 || colors.length === 0) return;

            const presetColors = colors;
            let maxMagnitude = 0;
            for (let m = 0; m < numMagnitudes; m++) {
                if (visualizerView.engine.visualizer.bands[m] > maxMagnitude) {
                    maxMagnitude = visualizerView.engine.visualizer.bands[m];
                }
            }
            const maxRadius = baseRadius + (maxMagnitude * baseRadius * 0.8);

            // Fill gradient from center outward
            const fillGradient = ctx.createRadialGradient(centerX, centerY, 0, centerX, centerY, maxRadius);
            for (let j = 0; j < presetColors.length; j++) {
                const color = presetColors[j];
                fillGradient.addColorStop(j / (presetColors.length - 1), color);
            }

            // Stroke gradient along the circle path
            const strokeGradient = ctx.createRadialGradient(centerX, centerY, baseRadius, centerX, centerY, maxRadius);
            for (let k = 0; k < presetColors.length; k++) {
                const strokeColor = presetColors[k];
                strokeGradient.addColorStop(k / (presetColors.length - 1), strokeColor);
            }

            ctx.beginPath();
            ctx.lineWidth = 3;
            ctx.fillStyle = fillGradient;
            ctx.strokeStyle = strokeGradient;

            for (let i = 0; i < numMagnitudes; i++) {
                const angle = (i / numMagnitudes) * 2 * Math.PI;
                const magnitude = visualizerView.engine.visualizer.bands[i] * baseRadius * 0.8;

                const x = centerX + Math.cos(angle) * (baseRadius + magnitude);
                const y = centerY + Math.sin(angle) * (baseRadius + magnitude);

                if (i === 0) {
                    ctx.moveTo(x, y);
                } else {
                    ctx.lineTo(x, y);
                }
            }
            ctx.closePath();

            ctx.fill();
            ctx.stroke();
        }

        Connections {
            target: visualizerView.engine ? visualizerView.engine.visualizer : null
            function onBandsChanged() {
                circleCanvas.requestPaint();
            }
        }
    }

    // Bars Visualizer (Style 0) - with 3 modes: bottom, center, top
    Item {
        id: barsContainer
        anchors.fill: parent
        z: 5
        visible: visualizerSettings.visualizerStyle === 0 && visualizerView.engine && visualizerView.engine.hasCurrent

        Repeater {
            model: visualizerView.engine ? visualizerView.engine.visualizer.bands : []

            Rectangle {
                width: visualizerSettings.visualizerBarSize
                height: visualizerView.height * (modelData || 0) * 0.6
                x: index * (visualizerSettings.visualizerBarSize + visualizerSettings.visualizerBarGap)

                // 3 modes: 0=bottom, 1=center, 2=top
                anchors.bottom: visualizerSettings.visualizerMode === 0 ? parent.bottom : undefined
                anchors.top: visualizerSettings.visualizerMode === 1 ? parent.top : undefined
                anchors.verticalCenter: visualizerSettings.visualizerMode === 2 ? parent.verticalCenter : undefined
                anchors.bottomMargin: 0
                anchors.topMargin: 0

                // Accent color from album art
                color: visualizerView.engine && visualizerView.engine.artworkAccentColor.isValid
                    ? visualizerView.engine.artworkAccentColor
                    : Kirigami.Theme.highlightColor
                opacity: visualizerSettings.visualizerBarOpacity
                radius: 1
            }
        }
    }

    // Gradient presets for visualizer colors (from Quester 1)
    property var gradientPresets: ({
        "rainbow": ["#ff0000", "#ff7f00", "#ffff00", "#00ff00", "#0000ff", "#4b0082", "#9400d3"],
        "fire": ["#ff0000", "#ff4500", "#ff8c00", "#ffd700", "#ffff00"],
        "ocean": ["#000080", "#0000ff", "#00bfff", "#00ffff", "#7fffd4"],
        "forest": ["#006400", "#228b22", "#32cd32", "#98fb98", "#adff2f"],
        "sunset": ["#8b0000", "#ff4500", "#ff8c00", "#ffa500", "#ffd700"],
        "ice": ["#00008b", "#0000cd", "#4169e1", "#6495ed", "#87ceeb", "#b0e0e6"],
        "vintage": ["#8b4513", "#a0522d", "#cd853f", "#deb887", "#f5deb3"],
        "neon": ["#ff00ff", "#ff1493", "#00ffff", "#7fff00", "#ffff00", "#ff8c00"]
    })

    // Settings
    Settings {
        id: visualizerSettings

        property int visualizerMode: 0       // 0: bottom, 1: center, 2: top
        property int visualizerStyle: 0      // 0: Bars, 1: Wave Circle
        property int visualizerBarSize: 20
        property int visualizerBarGap: 2
        property real visualizerBarOpacity: 1.0
        property string visualizerGradient: "rainbow"

        category: "Quester2"
    }

    // Close visualizer on click
    MouseArea {
        anchors.fill: parent
        onClicked: {
            if (visualizerView.appWindow) {
                visualizerView.appWindow.showLibrary();
            }
        }
    }
}