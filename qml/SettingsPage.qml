import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    title: qsTr("Settings")
    property var visualizerSettings: null

    Item {
        width: parent.width
        implicitHeight: content.implicitHeight + 2 * Kirigami.Units.largeSpacing

        ColumnLayout {
            id: content

            width: Math.min(600, root.width - 2 * Kirigami.Units.largeSpacing)
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Library")
                    }

                    SettingsLibrarySection { Layout.fillWidth: true }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("ListenBrainz")
                    }

                    SettingsListenBrainzSection { Layout.fillWidth: true }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Last.fm")
                    }

                    SettingsLastfmSection { Layout.fillWidth: true }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Visualizer")
                    }

                    SettingsVisualizerSection {
                        Layout.fillWidth: true
                        visualizerSettings: root.visualizerSettings
                    }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Shuffle")
                    }

                    SettingsShuffleSection { Layout.fillWidth: true }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Queue")
                    }

                    SettingsQueueSection { Layout.fillWidth: true }
                }
            }

            Kirigami.Card {
                Layout.fillWidth: true

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Heading {
                        level: 3
                        text: qsTr("Jellyfin")
                    }

                    SettingsJellyfinSection { Layout.fillWidth: true }
                }
            }
        }
    }
}
