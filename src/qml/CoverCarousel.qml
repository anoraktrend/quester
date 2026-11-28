// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

import QtQuick
import org.kde.kirigami as Kirigami

//! Old-school-iPod style album art for the Now Playing bar: the current
//! album's cover with a glass shine and a mirrored pseudo-reflection below.
//! Transitions play only when playback moves to a different album; tracks
//! from the same album never disturb the display.
Item {
    id: carousel

    property PlaylistModel queue
    property int currentIndex: -1
    property real size: Kirigami.Units.iconSizes.large

    implicitWidth: size
    implicitHeight: size * 1.45

    //! The album currently on display (artist + album identity).
    readonly property string displayKey: queue && currentIndex >= 0 ? queue.albumKeyFor(currentIndex) : ""
    onDisplayKeyChanged: {
        const url = queue && currentIndex >= 0 ? queue.coverUrlFor(currentIndex) : "";
        // Alternate the slide direction, like flipping through a carousel.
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

    Component.onCompleted: {
        frontSource = queue && currentIndex >= 0 ? queue.coverUrlFor(currentIndex) : "";
    }

    Item {
        id: coverArea

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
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

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
            Behavior on x {
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
            }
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

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
            Behavior on x {
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
            }
        }

        // Glass shine, the iPod signature.
        Rectangle {
            anchors.fill: parent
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
}
