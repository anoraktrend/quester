import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

// Plain ColumnLayout, not Kirigami.FormLayout: see SettingsLibrarySection.qml
// for why FormLayout spills out of its card.
ColumnLayout {
    id: root

    spacing: Kirigami.Units.smallSpacing

    Button {
        text: qsTr("Clear Queue")
        enabled: QueueManager.count > 0
        onClicked: QueueManager.clearQueue()
    }

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Remove all queued tracks and stop playback.")
    }
}
