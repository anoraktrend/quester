import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    property string authToken: ""
    property string status: ""

    Button {
        text: root.authToken
              ? qsTr("Complete Last.fm Authentication")
              : qsTr("Authenticate Last.fm")
        onClicked: {
            if (root.authToken) {
                root.status = qsTr("Completing Last.fm authentication…")
                StatisticsManager.completeLastfmAuth(root.authToken)
            } else {
                root.status = qsTr("Requesting Last.fm authorization…")
                StatisticsManager.startLastfmAuth()
            }
        }
        visible: !StatisticsManager.lastfmCredentialsValid
    }

    Label {
        text: root.status
        visible: root.status.length > 0
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Button {
        text: qsTr("Deauthenticate Last.fm")
        onClicked: {
            root.authToken = ""
            root.status = ""
            StatisticsManager.setLastfmCredentials("", "", "")
        }
        visible: StatisticsManager.lastfmCredentialsValid
    }

    Connections {
        target: StatisticsManager

        function onLastfmAuthTokenReceived(token, authUrl) {
            root.authToken = token
            if (Qt.openUrlExternally(authUrl)) {
                root.status = qsTr("Approve Quester in your browser, then return here and complete authentication.")
            } else {
                root.status = qsTr("Open this URL to authorize Quester: %1").arg(authUrl)
            }
        }

        function onLastfmAuthError(message) {
            root.status = message
        }

        function onLastfmCredentialsValidChanged(valid) {
            if (valid && root.authToken.length > 0) {
                root.authToken = ""
                root.status = qsTr("Authenticated as %1").arg(StatisticsManager.lastfmUsername)
            }
        }
    }
}
