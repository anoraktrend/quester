import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    property string lastSyncError: ""

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: JellyfinClient.connected
              ? qsTr("Connected to %1 as %2").arg(JellyfinClient.serverUrl).arg(JellyfinClient.username)
              : qsTr("Browse and stream your Jellyfin music library.")
    }

    TextField {
        id: jellyfinServerField
        Kirigami.FormData.label: qsTr("Server:")
        placeholderText: qsTr("https://jellyfin.example.org")
        text: JellyfinClient.serverUrl
        Layout.fillWidth: true
    }

    TextField {
        id: jellyfinUserField
        Kirigami.FormData.label: qsTr("Username:")
        text: JellyfinClient.username
        Layout.fillWidth: true
    }

    TextField {
        id: jellyfinPasswordField
        Kirigami.FormData.label: qsTr("Password:")
        echoMode: TextInput.Password
        Layout.fillWidth: true
    }

    RowLayout {
        Kirigami.FormData.label: " "

        Button {
            text: JellyfinClient.connected ? qsTr("Disconnect") : qsTr("Connect")
            onClicked: {
                if (JellyfinClient.connected) {
                    JellyfinClient.disconnectFromServer()
                } else {
                    JellyfinClient.connectToServer(
                                jellyfinServerField.text.trim(),
                                jellyfinUserField.text.trim(),
                                jellyfinPasswordField.text)
                }
            }
        }

        Button {
            text: qsTr("Sync Now")
            enabled: JellyfinClient.connected && !JellyfinClient.syncing
            onClicked: JellyfinClient.syncLibrary()
        }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        visible: JellyfinClient.syncing
        text: qsTr("Syncing library…")
    }

    Connections {
        target: JellyfinClient

        function onSyncFinished(success, error) {
            root.lastSyncError = success ? "" : error
        }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        visible: root.lastSyncError !== ""
        color: "tomato"
        text: root.lastSyncError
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
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("Tracks missing from your local folders stream from the server. Disconnecting hides them — nothing is deleted.")
    }
}
