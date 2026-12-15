import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

// Plain ColumnLayout, not Kirigami.FormLayout: see SettingsLibrarySection.qml
// for why FormLayout spills out of its card. Field labels are plain Labels
// above their control, the same shape SettingsVisualizerSection already used.
ColumnLayout {
    id: root

    spacing: Kirigami.Units.smallSpacing

    // Progress the page owns (the browser hand-off note). Anything the manager
    // discovered on its own — a dead session key, Last.fm's Pro gate — arrives
    // through lastfmStatusMessage and is shown underneath.
    property string status: ""

    // The pending token lives in the manager, not here: approving the request
    // means leaving the app, and Android may kill it while the user does.
    Button {
        text: StatisticsManager.lastfmPendingToken
              ? qsTr("Complete Last.fm Authentication")
              : qsTr("Authenticate Last.fm")
        onClicked: {
            if (StatisticsManager.lastfmPendingToken) {
                root.status = qsTr("Completing Last.fm authentication…")
                StatisticsManager.completeLastfmAuthNow()
            } else {
                root.status = qsTr("Requesting Last.fm authorization…")
                StatisticsManager.startLastfmAuth()
            }
        }
        visible: !StatisticsManager.lastfmCredentialsValid
    }

    Label {
        visible: text.length > 0
        text: root.status.length > 0 ? root.status : StatisticsManager.lastfmStatusMessage
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Label {
        visible: StatisticsManager.lastfmCredentialsValid
        text: qsTr("Signed in as %1").arg(StatisticsManager.lastfmUsername)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Button {
        text: qsTr("Deauthenticate Last.fm")
        onClicked: {
            root.status = ""
            StatisticsManager.setLastfmCredentials("", "", "")
        }
        visible: StatisticsManager.lastfmCredentialsValid
    }

    // Sign-in without a browser. On a phone the approval happens in another app
    // and Android is free to reclaim Quester while the user is there, so this is
    // the path that cannot be lost — at the cost of typing the password here.
    Kirigami.Separator {
        readonly property var appWindow: Kirigami.ApplicationWindow.window
        color: appWindow ? Qt.rgba(appWindow.themeTextColor.r,
                                   appWindow.themeTextColor.g,
                                   appWindow.themeTextColor.b, 0.2)
                         : Kirigami.Theme.textColor
        Layout.fillWidth: true
        visible: !StatisticsManager.lastfmCredentialsValid
    }

    Label {
        visible: !StatisticsManager.lastfmCredentialsValid
        text: qsTr("No browser? Sign in here instead. Quester sends the password to Last.fm once "
                 + "and keeps only the session key.")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        opacity: 0.8
    }

    Label {
        visible: !StatisticsManager.lastfmCredentialsValid
        text: qsTr("Username:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    TextField {
        id: lastfmUserField
        visible: !StatisticsManager.lastfmCredentialsValid
        placeholderText: qsTr("Last.fm username")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Label {
        visible: !StatisticsManager.lastfmCredentialsValid
        text: qsTr("Password:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    TextField {
        id: lastfmPassField
        visible: !StatisticsManager.lastfmCredentialsValid
        placeholderText: qsTr("Last.fm password")
        echoMode: TextField.Password
        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Button {
        visible: !StatisticsManager.lastfmCredentialsValid
        text: qsTr("Sign in with password")
        onClicked: {
            root.status = qsTr("Signing in to Last.fm…")
            StatisticsManager.signInLastfmWithPassword(lastfmUserField.text, lastfmPassField.text)
            lastfmPassField.text = ""
        }
    }

    // Last.fm only serves listening history to API keys whose owner subscribes
    // to Pro, which the built-in key's owner does not. Scrobbling works either
    // way; anyone with Pro can bring their own key and get the Wrapped block.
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

    Kirigami.Heading {
        level: 4
        text: qsTr("Own Last.fm API key")
    }

    Label {
        text: qsTr("Since 2026-12-01 Last.fm only answers history requests for API keys "
                 + "whose owner has a Pro subscription. Quester's built-in key still scrobbles "
                 + "but cannot read anything back; a key from your own Last.fm application "
                 + "restores the Last.fm block in Wrapped.")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        opacity: 0.8
    }

    Label {
        text: qsTr("API key:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    TextField {
        id: apiKeyField
        placeholderText: qsTr("Leave empty to use Quester's key")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        text: StatisticsManager.lastfmApiKey
        onEditingFinished: pushKeys()
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Label {
        text: qsTr("API secret:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    TextField {
        id: apiSecretField
        placeholderText: qsTr("Leave empty to use Quester's secret")
        echoMode: TextInput.Password
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        text: StatisticsManager.lastfmApiSecret
        onEditingFinished: pushKeys()
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    function pushKeys() {
        const key = apiKeyField.text.trim()
        const secret = apiSecretField.text.trim()
        if (key === StatisticsManager.lastfmApiKey && secret === StatisticsManager.lastfmApiSecret)
            return
        root.status = qsTr("Saving Last.fm API credentials…")
        StatisticsManager.setLastfmApiKeys(key, secret)
    }

    Connections {
        target: StatisticsManager

        function onLastfmAuthTokenReceived(token, authUrl) {
            if (Qt.openUrlExternally(authUrl)) {
                root.status = qsTr("Approve Quester in your browser. This page finishes on its own "
                                 + "once you do — it is safe to come back whenever.")
            } else {
                root.status = qsTr("No browser could be opened. Authorize Quester with this URL, "
                                 + "then return here: %1").arg(authUrl)
            }
        }

        function onLastfmAuthError(message) {
            root.status = message
        }

        // A finished handshake is the manager's news, not a local action: drop
        // the in-page note and the typed credentials, which are no longer needed.
        function onLastfmCredentialsValidChanged(valid) {
            if (valid) {
                root.status = ""
                lastfmUserField.text = ""
                lastfmPassField.text = ""
            }
        }
    }
}
