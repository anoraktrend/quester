// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Year-in-review statistics view (weekly/monthly/yearly/all-time).
Kirigami.ScrollablePage {
    id: wrappedView

    property int timePeriod: 0 // 0: Weekly, 1: Monthly, 2: Yearly, 3: All Time

    title: {
        if (timePeriod === 0) return i18n("Your Week in Music");
        if (timePeriod === 1) return i18n("Your Month in Music");
        if (timePeriod === 2) return i18n("Your Year in Music");
        return i18n("Your All-Time Music");
    }

    background: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }

    // Reusable square art thumbnail with rounded corners and a fallback icon
    component ArtThumbnail: Rectangle {
        id: artThumb
        property string artUrl: ""
        property int size: 48
        property bool circle: false
        property string artistName: ""

        width: size
        height: size
        radius: circle ? size / 2 : 6
        color: Qt.rgba(0, 0, 0, 0.3)
        clip: true

        Image {
            anchors.fill: parent
            source: artThumb.artUrl
            fillMode: Image.PreserveAspectCrop
            smooth: true
            visible: artThumb.artUrl !== ""
        }

        Kirigami.Icon {
            anchors.centerIn: parent
            width: parent.width * 0.5
            height: width
            source: "audio-x-generic"
            visible: artThumb.artUrl === ""
            opacity: 0.4
        }
    }

    ColumnLayout {
        id: mainLayout
        width: Math.min(600, root.width - 40)
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        spacing: Kirigami.Units.largeSpacing

        // Time period selector
        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.mediumSpacing

            QQC2.Button {
                text: i18n("Week")
                highlighted: wrappedView.timePeriod === 0
                onClicked: wrappedView.timePeriod = 0
                Layout.fillWidth: true
            }

            QQC2.Button {
                text: i18n("Month")
                highlighted: wrappedView.timePeriod === 1
                onClicked: wrappedView.timePeriod = 1
                Layout.fillWidth: true
            }

            QQC2.Button {
                text: i18n("Year")
                highlighted: wrappedView.timePeriod === 2
                onClicked: wrappedView.timePeriod = 2
                Layout.fillWidth: true
            }

            QQC2.Button {
                text: i18n("All Time")
                highlighted: wrappedView.timePeriod === 3
                onClicked: wrappedView.timePeriod = 3
                Layout.fillWidth: true
            }
        }

        // Summary stats
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.mediumSpacing

            Kirigami.Card {
                Layout.fillWidth: true
                background: Rectangle { color: Qt.rgba(0, 0, 0, 0.3); radius: 6 }

                contentItem: RowLayout {
                    spacing: Kirigami.Units.mediumSpacing

                    Kirigami.Card {
                        Layout.fillWidth: true
                        background: Rectangle { color: Qt.rgba(0, 0, 0, 0.3); radius: 6 }
                        contentItem: ColumnLayout {
                            Kirigami.Heading { level: 1; text: i18n("Total Playtime"); Layout.alignment: Qt.AlignHCenter }
                            Kirigami.Heading { level: 2; text: i18n("—"); Layout.alignment: Qt.AlignHCenter }
                        }
                    }

                    Kirigami.Card {
                        Layout.fillWidth: true
                        background: Rectangle { color: Qt.rgba(0, 0, 0, 0.3); radius: 6 }
                        contentItem: ColumnLayout {
                            Kirigami.Heading { level: 1; text: i18n("Total Tracks"); Layout.alignment: Qt.AlignHCenter }
                            Kirigami.Heading { level: 2; text: i18n("—"); Layout.alignment: Qt.AlignHCenter }
                        }
                    }

                    Kirigami.Card {
                        Layout.fillWidth: true
                        background: Rectangle { color: Qt.rgba(0, 0, 0, 0.3); radius: 6 }
                        contentItem: ColumnLayout {
                            Kirigami.Heading { level: 1; text: i18n("Unique Artists"); Layout.alignment: Qt.AlignHCenter }
                            Kirigami.Heading { level: 2; text: i18n("—"); Layout.alignment: Qt.AlignHCenter }
                        }
                    }

                    Kirigami.Card {
                        Layout.fillWidth: true
                        background: Rectangle { color: Qt.rgba(0, 0, 0, 0.3); radius: 6 }
                        contentItem: ColumnLayout {
                            Kirigami.Heading { level: 1; text: i18n("Unique Albums"); Layout.alignment: Qt.AlignHCenter }
                            Kirigami.Heading { level: 2; text: i18n("—"); Layout.alignment: Qt.AlignHCenter }
                        }
                    }
                }
            }

            // Top Artists
            Kirigami.Heading { level: 2; text: i18n("Top Artists") }

            GridView {
                Layout.fillWidth: true
                Layout.minimumHeight: 300
                cellWidth: 160
                cellHeight: 200
                model: 0 // placeholder - would connect to statistics backend

                delegate: Item {
                    width: 160
                    height: 200

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.mediumSpacing
                        color: "transparent"

                        Rectangle {
                            id: artistImageContainer
                            height: width
                            width: parent.width
                            anchors.top: parent.top
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Kirigami.Theme.viewBackgroundColor
                            radius: width / 2
                            border.width: 2
                            border.color: Kirigami.Theme.highlightColor

                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: ""
                                fillMode: Image.PreserveAspectCrop
                            }

                            QQC2.Label {
                                anchors.centerIn: parent
                                width: parent.width - 10
                                text: i18n("Artist")
                                color: Kirigami.Theme.textColor
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }

                        QQC2.Label {
                            y: artistImageContainer.y + artistImageContainer.height + 5
                            width: parent.width
                            text: i18n("Artist Name")
                            font.bold: true
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.textColor
                        }

                        QQC2.Label {
                            y: artistImageContainer.y + artistImageContainer.height + 22
                            width: parent.width
                            text: i18n("— plays")
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                }
            }

            // Top Tracks
            Kirigami.Heading { level: 2; text: i18n("Top Tracks"); Layout.topMargin: Kirigami.Units.largeSpacing }

            GridView {
                Layout.fillWidth: true
                Layout.minimumHeight: 300
                cellWidth: 160
                cellHeight: 200
                model: 0 // placeholder

                delegate: Item {
                    width: 160
                    height: 200

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.mediumSpacing
                        color: "transparent"

                        Rectangle {
                            id: trackImageContainer
                            height: width
                            width: parent.width
                            anchors.top: parent.top
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Kirigami.Theme.viewBackgroundColor
                            radius: 5

                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: ""
                                fillMode: Image.PreserveAspectCrop
                            }

                            QQC2.Label {
                                anchors.centerIn: parent
                                width: parent.width - 10
                                text: i18n("Track")
                                color: Kirigami.Theme.textColor
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }

                        QQC2.Label {
                            y: trackImageContainer.y + trackImageContainer.height + 5
                            width: parent.width
                            text: i18n("Track Title")
                            font.bold: true
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.textColor
                        }

                        QQC2.Label {
                            y: trackImageContainer.y + trackImageContainer.height + 22
                            width: parent.width
                            text: i18n("Artist Name")
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                }
            }

            // Top Albums
            Kirigami.Heading { level: 2; text: i18n("Top Albums"); Layout.topMargin: Kirigami.Units.largeSpacing }

            GridView {
                Layout.fillWidth: true
                Layout.minimumHeight: 300
                cellWidth: 160
                cellHeight: 200
                model: 0 // placeholder

                delegate: Item {
                    width: 160
                    height: 200

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.mediumSpacing
                        color: "transparent"

                        Rectangle {
                            id: albumImageContainer
                            height: width
                            width: parent.width
                            anchors.top: parent.top
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Kirigami.Theme.viewBackgroundColor
                            radius: 5
                            border.width: 2
                            border.color: Kirigami.Theme.highlightColor

                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: ""
                                fillMode: Image.PreserveAspectCrop
                            }

                            QQC2.Label {
                                anchors.centerIn: parent
                                width: parent.width - 10
                                text: i18n("Album")
                                color: Kirigami.Theme.textColor
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }

                        QQC2.Label {
                            y: albumImageContainer.y + albumImageContainer.height + 5
                            width: parent.width
                            text: i18n("Album Title")
                            font.bold: true
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.textColor
                        }

                        QQC2.Label {
                            y: albumImageContainer.y + albumImageContainer.height + 22
                            width: parent.width
                            text: i18n("Artist Name")
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                }
            }
        }
    }
}