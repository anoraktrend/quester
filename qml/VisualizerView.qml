import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Item {
    id: root

    // Viewport size constraints
    property int minViewportWidth: 100
    property int minViewportHeight: 100
    // Debounce timer for resize events (ms)
    property int resizeDebounceDelay: 100
    
    // Internal state
    property int _pendingWidth: -1
    property int _pendingHeight: -1
    property Timer _resizeTimer

    property var magnitudes: AudioVisualizer.magnitudes
    property var barColors: AudioVisualizer.barColors
    property string albumArt: ""
    property color fallbackColor: palette.text
    property real barOpacity: 1
    property alias settings: visualizerSettings
    // The album-art backdrop is drawn with two MultiEffect passes.  Shader effects
    // need an accelerated scene graph; on the software backend they render nothing,
    // which leaves the view with bars floating on the page colour.  The fallback is
    // the same two layers drawn directly.
    property bool _shaderEffects: GraphicsInfo.api !== GraphicsInfo.Software

    property var gradientColors: ({})

    signal clicked()

    // Debounced viewport size update
    function _updateViewportSize() {
        // Apply pending size if valid
        if (_pendingWidth > 0 && _pendingHeight > 0) {
            var finalWidth = Math.max(minViewportWidth, _pendingWidth);
            var finalHeight = Math.max(minViewportHeight, _pendingHeight);
            AudioVisualizer.width = finalWidth;
            AudioVisualizer.height = finalHeight;
            _pendingWidth = -1;
            _pendingHeight = -1;
        }
    }

    // Schedule a debounced update
    function _scheduleViewportUpdate(newWidth, newHeight) {
        _pendingWidth = newWidth;
        _pendingHeight = newHeight;
        if (_resizeTimer) {
            _resizeTimer.restart();
        }
    }

    onWidthChanged: {
        if (width >= minViewportWidth) {
            _scheduleViewportUpdate(width, height);
        }
    }
    onHeightChanged: {
        if (height >= minViewportHeight) {
            _scheduleViewportUpdate(width, height);
        }
    }
    function _updateThemeColors() {
        if (SystemTheme.available) {
            AudioVisualizer.updateSystemColors(SystemTheme.highlightColor,
                                               SystemTheme.textColor)
        } else {
            AudioVisualizer.updateSystemColors(Kirigami.Theme.highlightColor,
                                               Kirigami.Theme.textColor)
        }
    }

    Component.onCompleted: {
        // Starting directly in visualizer view (--view visualizer) never
        // triggers onVisibleChanged, so start when created visible
        if (visible) {
            AudioVisualizer.start();
        }

        // Initialize resize timer
        _resizeTimer = Qt.createQmlObject(
            "import QtQuick 2.15; Timer { interval: resizeDebounceDelay; running: false; repeat: false; onTriggered: root._updateViewportSize() }",
            root, "_resizeTimer"
        );
        
        // Set initial size with constraints
        var finalWidth = Math.max(minViewportWidth, width);
        var finalHeight = Math.max(minViewportHeight, height);
        if (finalWidth > 0)
            AudioVisualizer.width = finalWidth;
        if (finalHeight > 0)
            AudioVisualizer.height = finalHeight;

        root._updateThemeColors();
        
        // Pass settings to C++ backend
        AudioVisualizer.visualizerBarSize = visualizerSettings.visualizerBarSize;
        AudioVisualizer.visualizerBarGap = visualizerSettings.visualizerBarGap;

        var presets = JSON.parse(AudioVisualizer.loadVisualizerGradients());
        var tempColors = {};
        for (var key in presets) {
            if (presets.hasOwnProperty(key)) {
                var value = presets[key];
                if (Array.isArray(value)) {
                    tempColors[key] = value;
                } else if (typeof value === 'object' && value !== null && Array.isArray(value.colors)) {
                    tempColors[key] = value.colors;
                }
            }
        }
        gradientColors = tempColors;
    }
    Component.onDestruction: {
        if (_resizeTimer) {
            _resizeTimer.stop();
            _resizeTimer.destroy();
        }
    }
    onVisibleChanged: {
        if (visible) {
            AudioVisualizer.start();
        } else {
            AudioVisualizer.stop();
        }
    }

    Connections {
        target: SystemTheme
        enabled: SystemTheme.available
        function onPaletteChanged() {
            root._updateThemeColors()
        }
    }

    Connections {
        target: Qt.application
        enabled: Qt.platform.os === "android"
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive) {
                if (root.visible)
                    AudioVisualizer.start()
            } else if (root.visible) {
                AudioVisualizer.stop()
            }
        }
    }

    Settings {
        id: visualizerSettings

        property int  visualizerMode:       0
        property int  visualizerStyle:      0 // 0: Bars, 1: Wave Circle
        property int  visualizerBarSize:    20
        property int  visualizerBarGap:     2
        property real visualizerBarOpacity: 1.0
        property string visualizerGradient: "rainbow"
        property bool debugInstantQueueVisualizerTransition: false
        property real debugQueueVisualizerDurationFactor: 1.0

        category: "Quester"

        onVisualizerBarSizeChanged: AudioVisualizer.visualizerBarSize = visualizerBarSize
        onVisualizerBarGapChanged:  AudioVisualizer.visualizerBarGap  = visualizerBarGap
    }

    Image {
        id: bg

        anchors.fill: parent
        source: root._shaderEffects ? root.albumArt : ""
        visible: !root._shaderEffects
        // Its own opacity stands in for the effect's brightness reduction.
        opacity: 0.7
        z: -1
        fillMode: Image.PreserveAspectFit
    }

    Image {
        id: vizBgSource

        anchors.fill: parent
        source: root._shaderEffects ? root.albumArt : ""
        visible: false
        fillMode: Image.PreserveAspectCrop
    }

    // The blurred backdrop without a shader: draw the same artwork cropped, but
    // from a thumbnail.  Scaling a 48px image up with the bilinear filter is a
    // heavy blur, which is what the effect pass produces here.
    Image {
        id: softwareBlurBg

        anchors.fill: parent
        source: root.albumArt
        sourceSize: Qt.size(48, 48)
        visible: !root._shaderEffects
        opacity: 0.5
        smooth: true
        fillMode: Image.PreserveAspectCrop
        z: -2
    }

    MultiEffect {
        anchors.fill: parent
        source: vizBgSource
        blurEnabled: true
        blurMax: 64
        blur: 1
        saturation: 0.8
        brightness: -0.5
        visible: root._shaderEffects
    }

    MultiEffect {
        anchors.fill: parent
        source: bg
        brightness: -0.3
        visible: root._shaderEffects
    }

    Canvas {
        id: circleCanvas
        anchors.fill: parent
        visible: visualizerSettings.visualizerStyle === 1
        z: 6

        onPaint: {
            var ctx = getContext("2d");
            ctx.reset();

            var centerX = width / 2;
            var centerY = height / 2;
            var baseRadius = Math.min(width, height) / 4;
            var numMagnitudes = root.magnitudes.length;
            var colors = root.barColors;

            if (numMagnitudes === 0 || colors.length === 0) return;

            // Use barColors from AudioVisualizer (interpolated preset colors)
            var presetColors = colors;

            // Calculate the maximum extent for the gradient based on magnitudes
            var maxMagnitude = 0;
            for (var m = 0; m < numMagnitudes; m++) {
                if (root.magnitudes[m] > maxMagnitude) {
                    maxMagnitude = root.magnitudes[m];
                }
            }
            var maxRadius = baseRadius + (maxMagnitude * baseRadius * 0.8);

            // Create gradient for fill - from center outward using preset colors
            var fillGradient = ctx.createRadialGradient(centerX, centerY, 0, centerX, centerY, maxRadius);
            for (var j = 0; j < presetColors.length; j++) {
                var color = presetColors[j];
                fillGradient.addColorStop(j / (presetColors.length - 1), color);
            }

            // Create gradient for stroke - along the circle path
            var strokeGradient = ctx.createRadialGradient(centerX, centerY, baseRadius, centerX, centerY, maxRadius);
            for (var k = 0; k < presetColors.length; k++) {
                var strokeColor = presetColors[k];
                strokeGradient.addColorStop(k / (presetColors.length - 1), strokeColor);
            }

            ctx.beginPath();
            ctx.lineWidth = 3;
            ctx.fillStyle = fillGradient;
            ctx.strokeStyle = strokeGradient;

            // Draw the circular visualizer path
            for (var i = 0; i < numMagnitudes; i++) {
                var angle = (i / numMagnitudes) * 2 * Math.PI;
                var magnitude = root.magnitudes[i] * baseRadius * 0.8;

                var x = centerX + Math.cos(angle) * (baseRadius + magnitude);
                var y = centerY + Math.sin(angle) * (baseRadius + magnitude);

                if (i === 0) {
                    ctx.moveTo(x, y);
                } else {
                    ctx.lineTo(x, y);
                }
            }
            ctx.closePath();
            
            // Fill the shape with gradient
            ctx.fill();
            // Stroke the shape with gradient
            ctx.stroke();
        }

        Connections {
            target: AudioVisualizer
            function onMagnitudesChanged() {
                circleCanvas.requestPaint();
            }
        }
    }

    Item {
        anchors.fill: parent
        z: 6
        visible: visualizerSettings.visualizerStyle === 0

        Repeater {
            model: root.magnitudes

            Rectangle {
                width: visualizerSettings.visualizerBarSize
                height: root.height * (modelData || 0) * 0.6
                x: index * (visualizerSettings.visualizerBarSize + visualizerSettings.visualizerBarGap)
                anchors.bottom: visualizerSettings.visualizerMode === 0 ? parent.bottom : undefined
                anchors.top: visualizerSettings.visualizerMode === 1 ? parent.top : undefined
                anchors.verticalCenter: visualizerSettings.visualizerMode === 2 ? parent.verticalCenter : undefined
                anchors.bottomMargin: 0
                anchors.topMargin: 0
                color: root.barColors && root.barColors.length > index ? root.barColors[index] : root.fallbackColor
                opacity: root.barOpacity * visualizerSettings.visualizerBarOpacity
                radius: 1
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.clicked()
    }

}
