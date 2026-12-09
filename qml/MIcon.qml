import QtQuick
import org.kde.kirigami as Kirigami

// App icon: on Android renders a Material Symbols glyph (ligature name in
// `glyph`, font bundled in the APK) for the Material You look; elsewhere
// falls back to the Breeze icon theme via `breezeName`.
Item {
    id: root

    property string glyph: ""      // Material Symbols ligature, e.g. "play_arrow"
    property string breezeName: "" // icon theme name used off-Android
    property color color: Kirigami.Theme.textColor
    property real size: Kirigami.Units.iconSizes.medium

    readonly property bool useFont: Qt.platform.os === "android" && materialSymbolsFamily !== ""

    implicitWidth: size
    implicitHeight: size

    Kirigami.Icon {
        anchors.centerIn: parent
        visible: !root.useFont
        source: root.breezeName
        width: root.size
        height: root.size
        color: root.color
    }

    Text {
        anchors.centerIn: parent
        visible: root.useFont
        text: root.glyph
        font.family: materialSymbolsFamily
        font.pixelSize: root.size
        color: root.color
        // Material Symbols glyphs are designed on a 24px grid; nudge for optical centering
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
    }
}
