import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    Button {
        Kirigami.FormData.label: " "
        text: qsTr("Clear Queue")
        enabled: QueueManager.count > 0
        onClicked: QueueManager.clearQueue()
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("Remove all queued tracks and stop playback.")
    }
}
