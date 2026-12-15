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

    property string status: ""

    Label {
        text: StatisticsManager.credentialsValid
              ? qsTr("Connected as %1").arg(StatisticsManager.listenBrainzUsername)
              : qsTr("Create a ListenBrainz account and copy your user token from its settings page.")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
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
        Layout.fillWidth: true
        Layout.minimumWidth: 0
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
        Layout.minimumWidth: 0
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
