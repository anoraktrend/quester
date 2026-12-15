import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Plain ColumnLayout, not Kirigami.FormLayout: see SettingsLibrarySection.qml
// for why FormLayout spills out of its card. Field labels are plain Labels
// above their control, the same shape every other section now uses.
ColumnLayout {
    id: root

    spacing: Kirigami.Units.smallSpacing

    property var visualizerSettings: null

    Label {
        text: qsTr("Color Preset:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    ComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        model: AudioVisualizer.presetNames
        currentIndex: model.indexOf(AudioVisualizer.currentPreset)
        onActivated: AudioVisualizer.currentPreset = currentText
    }

    Label {
        text: qsTr("Appearance:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    ComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        model: [qsTr("Bottom Up"), qsTr("Top Down"), qsTr("Centered")]
        currentIndex: root.visualizerSettings ? root.visualizerSettings.visualizerMode : 0
        onActivated: if (root.visualizerSettings)
                         root.visualizerSettings.visualizerMode = currentIndex
    }

    Label {
        text: qsTr("Style:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    ComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        model: [qsTr("Bars"), qsTr("Wave Circle")]
        currentIndex: root.visualizerSettings ? root.visualizerSettings.visualizerStyle : 0
        onActivated: if (root.visualizerSettings)
                         root.visualizerSettings.visualizerStyle = currentIndex
    }

    Label {
        text: qsTr("Bar Size:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    SpinBox {
        from: 1
        to: 100
        value: root.visualizerSettings ? root.visualizerSettings.visualizerBarSize : 1
        onValueChanged: if (root.visualizerSettings)
                            root.visualizerSettings.visualizerBarSize = value
    }

    Label {
        text: qsTr("Bar Gap:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    SpinBox {
        from: 0
        to: 50
        value: root.visualizerSettings ? root.visualizerSettings.visualizerBarGap : 0
        onValueChanged: if (root.visualizerSettings)
                            root.visualizerSettings.visualizerBarGap = value
    }

    Label {
        text: qsTr("Bar Opacity:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Slider {
        Layout.fillWidth: true
        from: 0.1
        to: 1
        value: root.visualizerSettings ? root.visualizerSettings.visualizerBarOpacity : 1
        onValueChanged: if (root.visualizerSettings)
                            root.visualizerSettings.visualizerBarOpacity = value
    }

    Kirigami.Separator {
        // Separator colors come from Kirigami.Theme, which on Android is not
        // the wallpaper palette; use the window's themed text color instead.
        readonly property var appWindow: Kirigami.ApplicationWindow.window
        color: appWindow ? Qt.rgba(appWindow.themeTextColor.r,
                                   appWindow.themeTextColor.g,
                                   appWindow.themeTextColor.b, 0.2)
                         : Kirigami.Theme.textColor
        Layout.fillWidth: true
        visible: debugBuild
    }

    Kirigami.Heading {
        level: 4
        text: qsTr("Debug Animation Overrides")
        visible: debugBuild
    }

    Label {
        text: qsTr("Queue / visualizer:")
        wrapMode: Text.Wrap
        visible: debugBuild
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    CheckBox {
        text: qsTr("Switch instantly")
        checked: root.visualizerSettings
                 ? root.visualizerSettings.debugInstantQueueVisualizerTransition : false
        visible: debugBuild
        onToggled: {
            if (root.visualizerSettings)
                root.visualizerSettings.debugInstantQueueVisualizerTransition = checked
        }
    }

    Label {
        text: qsTr("Local duration scale:")
        wrapMode: Text.Wrap
        visible: debugBuild
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Slider {
        Layout.fillWidth: true
        from: 0.25
        to: 3.0
        stepSize: 0.25
        snapMode: Slider.SnapAlways
        value: root.visualizerSettings
               ? root.visualizerSettings.debugQueueVisualizerDurationFactor : 1.0
        visible: debugBuild
        onMoved: {
            if (root.visualizerSettings)
                root.visualizerSettings.debugQueueVisualizerDurationFactor = value
        }
    }

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Scales only this transition after the KDE animation speed is applied.")
        visible: debugBuild
    }
}
