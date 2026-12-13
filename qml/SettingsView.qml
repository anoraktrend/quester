import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// In-window Settings view, toggled by coverFlow.state === "settingsView".
// Same layout on desktop and Android: all changes apply immediately.
Item {
    id: root

    property var visualizerSettings: null

    signal closed()

    // The window's SystemTheme-derived palette (see main.qml). Kirigami chrome
    // (Card, Heading, Separator) paints itself from Kirigami.Theme, which on
    // Android is Kirigami's stock fallback palette — never the wallpaper's
    // Material You colors — so this view cannot rely on Kirigami chrome colors
    // (same reason the Android header/drawer are custom; see main.qml).
    readonly property var appWindow: Kirigami.ApplicationWindow.window

    // Fallback for controls that the Kirigami theme sync does not visit. The
    // synced controls derive their own Material colors from the theme owned by
    // their settings card (see ThemedCard below).
    Material.theme: root.appWindow && root.appWindow.themeDark ? Material.Dark : Material.Light
    Material.background: root.appWindow ? root.appWindow.themeBackgroundColor : "#1a1a1a"
    Material.foreground: root.appWindow ? root.appWindow.themeTextColor : "#ffffff"
    Material.primary: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"
    Material.accent: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"

    component ThemedHeading: Kirigami.Heading {
        color: root.appWindow ? root.appWindow.themeTextColor : Kirigami.Theme.textColor
    }

    component ThemedCard: Kirigami.Card {
        // Kirigami's Material theme definition derives Material.theme and the
        // other Material colors from the Kirigami theme of each item it syncs.
        // The settings page itself inherits Kirigami's stock light fallback, so
        // every stock control came out with light raised buttons and
        // light-on-light fields. A colour set only propagates from an item that
        // owns its theme data, hence `inherit: false` here on each card.
        Kirigami.Theme.inherit: false
        Kirigami.Theme.backgroundColor: root.appWindow ? root.appWindow.themeBackgroundColor : "#1a1a1a"
        Kirigami.Theme.alternateBackgroundColor: root.appWindow ? root.appWindow.themeAlternateBackgroundColor : "#333333"
        Kirigami.Theme.textColor: root.appWindow ? root.appWindow.themeTextColor : "#ffffff"
        Kirigami.Theme.highlightColor: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"
        Kirigami.Theme.highlightedTextColor: root.appWindow ? root.appWindow.themeHighlightedTextColor : "#ffffff"

        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: root.appWindow ? root.appWindow.themeCardBackgroundColor
                                  : Kirigami.Theme.alternateBackgroundColor
        }
    }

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

        ThemedHeading {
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

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("Library")
                        }

                        SettingsLibrarySection { Layout.fillWidth: true }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("ListenBrainz")
                        }

                        SettingsListenBrainzSection { Layout.fillWidth: true }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("Last.fm")
                        }

                        SettingsLastfmSection { Layout.fillWidth: true }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("Visualizer")
                        }

                        SettingsVisualizerSection {
                            Layout.fillWidth: true
                            visualizerSettings: root.visualizerSettings
                        }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("Shuffle")
                        }

                        SettingsShuffleSection { Layout.fillWidth: true }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
                            level: 3
                            text: qsTr("Queue")
                        }

                        SettingsQueueSection { Layout.fillWidth: true }
                    }
                }

                ThemedCard {
                    Layout.fillWidth: true

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing

                        ThemedHeading {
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
