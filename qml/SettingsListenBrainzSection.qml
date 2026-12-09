import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    property string status: ""

    Label {
        text: StatisticsManager.credentialsValid
              ? qsTr("Connected as %1").arg(StatisticsManager.listenBrainzUsername)
              : qsTr("Create a ListenBrainz account and copy your user token from its settings page.")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Button {
        text: qsTr("Open ListenBrainz settings")
        onClicked: Qt.openUrlExternally("https://listenbrainz.org/settings/")
    }

    TextField {
        id: listenbrainzTokenField

        placeholderText: qsTr("ListenBrainz user token")
        text: StatisticsManager.listenBrainzToken
        echoMode: TextField.Password
    }

    Button {
        text: qsTr("Connect ListenBrainz Account")
        visible: !StatisticsManager.credentialsValid
        onClicked: {
            root.status = qsTr("Validating ListenBrainz token…")
            StatisticsManager.setListenBrainzCredentials(listenbrainzTokenField.text, "")
            StatisticsManager.validateListenBrainzCredentials()
        }
    }

    Button {
        text: qsTr("Disconnect ListenBrainz")
        visible: StatisticsManager.credentialsValid
        onClicked: {
            StatisticsManager.setListenBrainzCredentials("", "")
            listenbrainzTokenField.text = ""
            root.status = ""
        }
    }

    Label {
        text: root.status
        visible: root.status.length > 0
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Connections {
        target: StatisticsManager

        function onListenBrainzCredentialsError(message) {
            root.status = message
        }

        function onCredentialsValidChanged(valid) {
            if (valid) {
                root.status = qsTr("Connected to ListenBrainz as %1.")
                        .arg(StatisticsManager.listenBrainzUsername)
                listenbrainzTokenField.text = StatisticsManager.listenBrainzToken
            }
        }
    }
}
