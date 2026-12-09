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

                ColumnLayout {
                    width: parent.width

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Visualizer Settings")
                    }

                    SettingsVisualizerSection {
                        Layout.fillWidth: true
                        visualizerSettings: settingsWindow.visualizerSettings
                    }
                }
            }

            // Shuffle Tab
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                ColumnLayout {
                    width: parent.width

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Musical Shuffle")
                    }
                    SettingsShuffleSection { Layout.fillWidth: true }

                    Kirigami.Separator { Layout.fillWidth: true }

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Queue")
                    }
                    SettingsQueueSection { Layout.fillWidth: true }
                }
            }

            // Jellyfin Tab
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                ColumnLayout {
                    width: parent.width

                    Kirigami.Heading {
                        level: 4
                        text: qsTr("Jellyfin Server")
                    }

                    SettingsJellyfinSection { Layout.fillWidth: true }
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
