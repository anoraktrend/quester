import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    property var visualizerSettings: null

    Label {
        text: qsTr("Color Preset:")
    }

    ComboBox {
        model: AudioVisualizer.presetNames
        currentIndex: model.indexOf(AudioVisualizer.currentPreset)
        onActivated: AudioVisualizer.currentPreset = currentText
    }

    Label {
        text: qsTr("Appearance:")
    }

    ComboBox {
        model: [qsTr("Bottom Up"), qsTr("Top Down"), qsTr("Centered")]
        currentIndex: root.visualizerSettings ? root.visualizerSettings.visualizerMode : 0
        onActivated: if (root.visualizerSettings)
                         root.visualizerSettings.visualizerMode = currentIndex
    }

    Label {
        text: qsTr("Style:")
    }

    ComboBox {
        model: [qsTr("Bars"), qsTr("Wave Circle")]
        currentIndex: root.visualizerSettings ? root.visualizerSettings.visualizerStyle : 0
        onActivated: if (root.visualizerSettings)
                         root.visualizerSettings.visualizerStyle = currentIndex
    }

    Label {
        text: qsTr("Bar Size:")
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
    }

    Slider {
        from: 0.1
        to: 1
        value: root.visualizerSettings ? root.visualizerSettings.visualizerBarOpacity : 1
        onValueChanged: if (root.visualizerSettings)
                            root.visualizerSettings.visualizerBarOpacity = value
    }

    Kirigami.Separator {
        Layout.fillWidth: true
        visible: debugBuild
    }

    Kirigami.Heading {
        level: 4
        text: qsTr("Debug Animation Overrides")
        visible: debugBuild
    }

    CheckBox {
        Kirigami.FormData.label: qsTr("Queue / visualizer:")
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
        visible: debugBuild
    }

    Slider {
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
        wrapMode: Text.Wrap
        text: qsTr("Scales only this transition after the KDE animation speed is applied.")
        visible: debugBuild
    }
}
