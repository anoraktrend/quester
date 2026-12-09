import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import net.helltop.quester 1.0
import net.helltop.quester
import org.kde.kirigami as Kirigami

Window {
    id: settingsWindow
    property int defaultTab: 0
    property string lastSyncError: ""
    property var visualizerSettings: null

    // Store initial values for cancel functionality
    property var initialValues: ({})

    title: qsTr("Settings")
    width: 500
    height: 500
    visible: false
    color: Kirigami.Theme.backgroundColor
    onVisibleChanged: {
        if (visible) {
            settingsTabBar.currentIndex = defaultTab;
            storeInitialValues();
        }
    }

    function storeInitialValues() {
        initialValues = {
            // General settings
            "watchDirectories": settings.value("library/watchDirectories"),
            "shuffleAlgorithm": QueueManager.shuffleAlgorithm,
            "albumInterleaveMaxRun": QueueManager.albumInterleaveMaxRun,
            // Visualizer settings
            "visualizerMode": visualizerView.settings.visualizerMode,
            "visualizerStyle": visualizerView.settings.visualizerStyle,
            "visualizerBarSize": visualizerView.settings.visualizerBarSize,
            "visualizerBarGap": visualizerView.settings.visualizerBarGap,
            "visualizerBarOpacity": visualizerView.settings.visualizerBarOpacity,
            "visualizerGradient": visualizerView.settings.visualizerGradient,
            "debugInstantQueueVisualizerTransition": visualizerSettings
                                                         ? visualizerSettings.debugInstantQueueVisualizerTransition : false,
            "debugQueueVisualizerDurationFactor": visualizerSettings
                                                      ? visualizerSettings.debugQueueVisualizerDurationFactor : 1.0,
        };
    }

    function restoreInitialValues() {
        // General settings
        if (initialValues.watchDirectories) {
            settings.setValue("library/watchDirectories", initialValues.watchDirectories);
        }
        QueueManager.setShuffleAlgorithm(initialValues.shuffleAlgorithm);
        QueueManager.setAlbumInterleaveMaxRun(initialValues.albumInterleaveMaxRun);
        // Visualizer settings
        visualizerView.settings.visualizerMode = initialValues.visualizerMode;
        visualizerView.settings.visualizerStyle = initialValues.visualizerStyle;
        visualizerView.settings.visualizerBarSize = initialValues.visualizerBarSize;
        visualizerView.settings.visualizerBarGap = initialValues.visualizerBarGap;
        visualizerView.settings.visualizerBarOpacity = initialValues.visualizerBarOpacity;
        visualizerView.settings.visualizerGradient = initialValues.visualizerGradient;
        if (visualizerSettings) {
            visualizerSettings.debugInstantQueueVisualizerTransition =
                initialValues.debugInstantQueueVisualizerTransition;
            visualizerSettings.debugQueueVisualizerDurationFactor =
                initialValues.debugQueueVisualizerDurationFactor;
        }
        // (projectM settings removed)
    }

    Settings {
        id: settings
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        TabBar {
            id: settingsTabBar

            Layout.fillWidth: true

            TabButton {
                text: qsTr("General")
            }

            TabButton {
                text: qsTr("Visualizer")
            }

            TabButton {
                text: qsTr("Shuffle")
            }

            TabButton {
                text: qsTr("Jellyfin")
            }

        }

        StackLayout {
            currentIndex: settingsTabBar.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true

            // General Tab
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                ColumnLayout {
                    width: parent.width

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Library Settings")
                    }
                    SettingsLibrarySection { Layout.fillWidth: true }

                    Kirigami.Separator { Layout.fillWidth: true }

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("ListenBrainz Settings")
                    }
                    SettingsListenBrainzSection { Layout.fillWidth: true }

                    Kirigami.Separator { Layout.fillWidth: true }

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Last.fm Authentication")
                    }
                    SettingsLastfmSection { Layout.fillWidth: true }
                }
            }

            // Visualizer Tab
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                SettingsVisualizerSection {
                    width: parent.width
                    visualizerSettings: settingsWindow.visualizerSettings
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                Kirigami.FormLayout {
                    width: parent.width

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Musical Shuffle")
                    }

                    ComboBox {
                        Kirigami.FormData.label: qsTr("Shuffle algorithm:")
                        model: [
                            qsTr("Spotify-style dither"),
                            qsTr("Pure random"),
                            qsTr("Album interleave"),
                            qsTr("GIST musical")
                        ]
                        currentIndex: QueueManager.shuffleAlgorithm
                        onActivated: QueueManager.setShuffleAlgorithm(currentIndex)
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: {
                            switch (QueueManager.shuffleAlgorithm) {
                            case 1:
                                return qsTr("Pure random produces a uniformly shuffled track order.")
                            case 2:
                                return qsTr("Album interleave creates randomly sized runs up to the configured limit, switching albums whenever possible.")
                            case 3:
                                return qsTr("GIST compares audio features to create a musically informed order. Tracks without analyzed features use Spotify-style dither.")
                            default:
                                return qsTr("Spotify-style dither spreads artist and album groups with randomized spacing.")
                            }
                        }
                    }

                    SpinBox {
                        Kirigami.FormData.label: qsTr("Album run limit:")
                        from: 1
                        to: 2147483647
                        editable: true
                        value: QueueManager.albumInterleaveMaxRun
                        visible: QueueManager.shuffleAlgorithm === 2
                        onValueModified: QueueManager.setAlbumInterleaveMaxRun(value)
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        visible: QueueManager.shuffleAlgorithm === 2
                        text: QueueManager.albumInterleaveMaxRun === 1
                              ? qsTr("Album runs contain one track. Other albums are interleaved whenever possible.")
                              : qsTr("Each album run randomly contains 1 to %1 tracks. Other albums are interleaved whenever possible.").arg(QueueManager.albumInterleaveMaxRun)
                    }

                    Button {
                        Kirigami.FormData.label: " "
                        text: QueueManager.gistScanInProgress
                              ? qsTr("Analyzing library…")
                              : qsTr("Scan library for GIST features")
                        enabled: !QueueManager.gistScanInProgress
                        onClicked: QueueManager.scanGistFeatures()
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        visible: QueueManager.gistScanInProgress && QueueManager.gistScanTotal > 0
                        from: 0
                        to: Math.max(1, QueueManager.gistScanTotal)
                        value: QueueManager.gistScanCompleted
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: QueueManager.gistScanInProgress
                              ? (QueueManager.gistScanTotal > 0
                                 ? qsTr("Scanned %1 of %2 tracks.").arg(QueueManager.gistScanCompleted).arg(QueueManager.gistScanTotal)
                                 : qsTr("Audio analysis is running in the background."))
                              : qsTr("Run this scan once to analyze local library tracks. Results are saved and reused for future shuffles.")
                    }

                    Kirigami.Separator {
                        Layout.fillWidth: true
                    }

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Queue")
                    }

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
            }

            // Jellyfin Tab
            Kirigami.FormLayout {
                width: parent.width

                Kirigami.Heading {
                    level: 4
                    text: qsTr("Jellyfin Server")
                }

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
                        settingsWindow.lastSyncError = success ? "" : error
                    }
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: settingsWindow.lastSyncError !== ""
                    color: "tomato"
                    text: settingsWindow.lastSyncError
                }

                Kirigami.Separator {
                    Layout.fillWidth: true
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Tracks missing from your local folders stream from the server. Disconnecting hides them — nothing is deleted.")
                }
            }

        }

        // Action buttons at the bottom
        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.mediumSpacing

            Button {
                text: qsTr("Cancel")
                onClicked: {
                    restoreInitialValues();
                    settingsWindow.visible = false;
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Button {
                text: qsTr("Apply")
                onClicked: {
                    // Settings are applied immediately, just store the new initial values
                    storeInitialValues();
                }
            }

            Button {
                text: qsTr("OK")
                onClicked: {
                    storeInitialValues();
                    settingsWindow.visible = false;
                }
            }

        }

    }

}
