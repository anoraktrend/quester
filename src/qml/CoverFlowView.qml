// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

//! Horizontal CoverFlow-style PathView with iPod-style reflections.
CoverFlowView {
    id: coverFlow

    property string viewMode: "flow" // "flow", "grid", "artists", "browser"
    property PlaylistModel playlist
    property AudioEngine engine
    property var appWindow

    anchors.fill: parent
    clip: false

    // PathView with iPod-style reflections
    PathView {
        id: pathView

        visible: coverFlow.viewMode === "flow"
        anchors.fill: parent
        z: 2
        model: coverFlow.playlist
        pathItemCount: {
            var c = Math.floor(width / 140);
            return Math.max(5, c % 2 === 0 ? c + 1 : c);
        }
        preferredHighlightBegin: 0.5
        preferredHighlightEnd: 0.5
        highlightRangeMode: PathView.StrictlyEnforceRange
        currentIndex: coverFlow.engine.currentIndex

        onCurrentIndexChanged: {
            if (coverFlow.engine && currentIndex >= 0) {
                coverFlow.engine.play(currentIndex);
            }
        }

        Behavior on currentIndex {
            NumberAnimation {
                duration: 500
                easing.type: Easing.InOutQuad
            }
        }

        transform: Scale {
            id: pathViewScale
            origin.x: pathView.width / 2
            origin.y: pathView.height / 2
            xScale: 1
            yScale: 1
        }

        delegate: Item {
            id: coverDelegate
            width: 200
            height: 200
            visible: coverFlow.viewMode === "flow"
            scale: PathView.iconScale !== undefined ? PathView.iconScale : 1
            opacity: PathView.iconOpacity !== undefined ? PathView.iconOpacity : 1
            z: PathView.z !== undefined ? PathView.z : 0

            // iPod-style reflection using MultiEffect
            MultiEffect {
                id: reflection

                source: mainContent
                anchors.top: mainContent.bottom
                anchors.topMargin: 2
                width: mainContent.width
                height: mainContent.height
                visible: coverDelegate.model.coverUrl !== ""
                blurEnabled: true
                blur: 0.5
                maskEnabled: true
                maskSource: reflectionMask
                opacity: 0.4

                // Flip the reflection vertically
                transform: Rotation {
                    origin.y: height / 2
                    angle: 180
                    axis { x: 1; y: 0; z: 0 }
                }
            }

            Item {
                id: reflectionMask
                width: reflection.width
                height: reflection.height
                visible: false

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0; color: "white" }
                        GradientStop { position: 0.5; color: "transparent" }
                    }
                }
            }

            Rectangle {
                id: mainContent
                anchors.fill: parent
                color: Kirigami.Theme.viewBackgroundColor
                radius: 5
                border.width: model.coverUrl !== "" ? 2 : 0
                border.color: Kirigami.Theme.highlightColor
                antialiasing: true
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    source: model.coverUrl
                    fillMode: Image.PreserveAspectCrop
                }

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 10
                    text: model.title
                    color: Kirigami.Theme.textColor
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    visible: model.coverUrl === ""
                }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) {
                            contextMenu.popup();
                        } else {
                            coverFlow.engine.play(model.sourceIndex);
                        }
                    }

                    Menu {
                        id: contextMenu
                        MenuItem {
                            text: i18n("Play")
                            onTriggered: coverFlow.engine.play(model.sourceIndex)
                        }
                        MenuItem {
                            text: i18n("Add to Queue")
                            onTriggered: coverFlow.appWindow.addToQueue(model.sourceIndex)
                        }
                        MenuItem {
                            text: i18n("Remove from Library")
                            onTriggered: coverFlow.playlist.removeRow(model.sourceIndex)
                        }
                    }
                }
            }
        }

        path: Path {
            startX: 0
            startY: coverFlow.height / 2

            PathAttribute { name: "iconScale"; value: 0.5 }
            PathAttribute { name: "iconOpacity"; value: 0.6 }
            PathAttribute { name: "z"; value: 0 }

            PathLine { x: coverFlow.width * 0.5; y: coverFlow.height / 2 }

            PathAttribute { name: "iconScale"; value: 1.2 }
            PathAttribute { name: "iconOpacity"; value: 1 }
            PathAttribute { name: "z"; value: 100 }

            PathLine { x: coverFlow.width; y: coverFlow.height / 2 }

            PathAttribute { name: "iconScale"; value: 0.5 }
            PathAttribute { name: "iconOpacity"; value: 0.6 }
            PathAttribute { name: "z"; value: 0 }
        }
    }
}