import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// In-window Settings view, toggled by coverFlow.state === "settingsView".
// Same layout on desktop and Android: all changes apply immediately.
Item {
    id: root

    property var visualizerSettings: null

    signal closed()

    RowLayout {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.smallSpacing
        spacing: Kirigami.Units.smallSpacing

        Button {
            text: qsTr("Back")
            icon.name: "go-previous"
            flat: true
            onClicked: root.closed()
        }

        Kirigami.Heading {
            level: 2
            text: qsTr("Settings")
            Layout.fillWidth: true
        }
    }

    ScrollView {
        id: scroll

        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.smallSpacing
        clip: true

        Item {
            width: scroll.availableWidth
            implicitHeight: content.implicitHeight

            ColumnLayout {
                id: content

                width: Math.min(700, parent.width)
                anchors.horizontalCenter: parent.horizontalCenter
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
}
