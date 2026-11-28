// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

//! Cover carousel for the Now Playing bar: shows current album with glass
//! shine and reflection, plus previous/next albums in the queue. Clicking
//! previous/next jumps to the first track of that album.
Item {
    id: carousel

    property PlaylistModel queue
    property int currentIndex: -1
    property AudioEngine engine
    property real size: Kirigami.Units.iconSizes.large
    property bool expanded: false

    implicitWidth: size
    implicitHeight: size * 1.45

    //! The album currently on display (artist + album identity).
    readonly property string displayKey: queue && currentIndex >= 0 ? queue.albumKeyFor(currentIndex) : ""
    onDisplayKeyChanged: {
        const url = queue && currentIndex >= 0 ? queue.coverUrlFor(currentIndex) : "";
        if (carousel.active === 0) {
            carousel.backSource = url;
            carousel.active = 1;
        } else {
            carousel.frontSource = url;
            carousel.active = 0;
        }
    }

    //! 0 = layer A in front, 1 = layer B in front.
    property int active: 0
    property string frontSource
    property string backSource

    // Pre-computed album queue for prev/next navigation
    property var albumQueue: queue ? queue.albumQueue() : []

    function albumIndexForKey(key) {
        for (let i = 0; i < albumQueue.length; ++i) {
            if (albumQueue[i].albumKey === key) return i;
        }
        return -1;
    }

    function goToAlbum(index) {
        if (index < 0 || index >= albumQueue.length) return;
        const row = albumQueue[index].firstTrackRow;
        if (engine) engine.play(row);
    }

    function goToPrevAlbum() {
        const currentKey = displayKey;
        const idx = albumIndexForKey(currentKey);
        if (idx > 0) goToAlbum(idx - 1);
    }

    function goToNextAlbum() {
        const currentKey = displayKey;
        const idx = albumIndexForKey(currentKey);
        if (idx >= 0 && idx < albumQueue.length - 1) goToAlbum(idx + 1);
    }

    Component.onCompleted: {
        frontSource = queue && currentIndex >= 0 ? queue.coverUrlFor(currentIndex) : "";
    }

    Item {
        id: coverArea

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: carousel.size

        // Previous album (left side, smaller)
        Image {
            id: prevImage

            anchors.left: parent.left
            anchors.leftMargin: carousel.size * 0.15
            anchors.verticalCenter: parent.verticalCenter
            width: carousel.size * 0.55
            height: width
            source: {
                const idx = albumIndexForKey(displayKey);
                return (idx > 0 && albumQueue.length > 1) ? albumQueue[idx - 1].coverUrl : "";
            }
            visible: source.toString() !== "" && status !== Image.Error
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            opacity: 0.5
            transform: Scale { origin.x: width/2; origin.y: height/2; xScale: 0.8; yScale: 0.8 }

            Behavior on opacity { NumberAnimation { duration: 200 } }
            Behavior on x { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
        }

        // Main album cover (center)
        Item {
            id: mainCoverItem
            anchors.centerIn: parent
            width: carousel.size
            height: carousel.size

            Image {
                id: imageA
                anchors.fill: parent
                source: carousel.frontSource
                visible: opacity > 0.01
                opacity: carousel.active === 0 ? 1 : 0
                x: carousel.active === 0 ? 0 : -width
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                sourceSize: Qt.size(carousel.size * 2, carousel.size * 2)

                Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                Behavior on x { NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic } }
            }
            Image {
                id: imageB
                anchors.fill: parent
                source: carousel.backSource
                visible: opacity > 0.01
                opacity: carousel.active === 1 ? 1 : 0
                x: carousel.active === 1 ? 0 : carousel.width
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                sourceSize: Qt.size(carousel.size * 2, carousel.size * 2)

                Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                Behavior on x { NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic } }
            }

            // Glass shine
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.42) }
                    GradientStop { position: 0.32; color: Qt.rgba(1, 1, 1, 0.14) }
                    GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0.0) }
                    GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    if (!carousel.expanded && root.engine) {
                        root.engine.visualizer.active = false;
                        root.showNowPlaying();
                    }
                }
            }
        }

        // Next album (right side, smaller)
        Image {
            id: nextImage

            anchors.right: parent.right
            anchors.rightMargin: carousel.size * 0.15
            anchors.verticalCenter: parent.verticalCenter
            width: carousel.size * 0.55
            height: width
            source: {
                const idx = albumIndexForKey(displayKey);
                return (idx >= 0 && idx < albumQueue.length - 1) ? albumQueue[idx + 1].coverUrl : "";
            }
            visible: source.toString() !== "" && status !== Image.Error
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            opacity: 0.5
            transform: Scale { origin.x: width/2; origin.y: height/2; xScale: 0.8; yScale: 0.8 }

            Behavior on opacity { NumberAnimation { duration: 200 } }
            Behavior on x { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
        }

        // Glass shine on main cover
        Rectangle {
            anchors.fill: mainCoverItem
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.42) }
                GradientStop { position: 0.32; color: Qt.rgba(1, 1, 1, 0.14) }
                GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0.0) }
                GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
            }
        }
    }

    // Mirrored pseudo-reflection, fading into the bar's background.
    Image {
        id: reflection

        anchors.top: coverArea.bottom
        anchors.left: coverArea.left
        width: coverArea.width
        height: carousel.size * 0.45
        source: carousel.frontSource
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        sourceSize: Qt.size(carousel.size * 2, carousel.size)
        opacity: 0.4
        transform: Scale {
            yScale: -1
            origin.y: reflection.height / 2
        }
    }
    Rectangle {
        anchors.top: coverArea.bottom
        anchors.left: coverArea.left
        width: coverArea.width
        height: reflection.height
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0) }
            GradientStop { position: 1.0; color: Kirigami.Theme.alternateBackgroundColor }
        }
    }

    Kirigami.Icon {
        anchors.centerIn: coverArea
        width: Kirigami.Units.iconSizes.medium
        height: Kirigami.Units.iconSizes.medium
        source: "media-optical-audio"
        visible: frontSource.toString() === "" && backSource.toString() === ""
    }

    // Tap handlers for prev/next
    MouseArea {
        anchors.fill: prevImage
        enabled: prevImage.visible
        onClicked: goToPrevAlbum()
        cursorShape: Qt.PointingHandCursor
    }
    MouseArea {
        anchors.fill: nextImage
        enabled: nextImage.visible
        onClicked: goToNextAlbum()
        cursorShape: Qt.PointingHandCursor
    }
}