import QtQuick
import QtQuick.Controls.impl
import org.kde.kirigami as Kirigami

// App icon: on Android renders a Material Symbols glyph (ligature name in
// `glyph`, font bundled in the APK) for the Material You look; elsewhere draws
// the bundled Breeze symbolic theme through the style's own icon label.
//
// The label has to be the style's: `color` is only honoured as a tint by
// QQuickIconImage, which is what IconLabel paints with. Kirigami.Icon ignores
// `color` when no platform theme plugin is loaded - measured on PureDarwin and
// offscreen: the glyph came out at the artwork's hardcoded currentColor
// (#232629) whatever the caller asked for, so the play button drew a black
// triangle on its accent disc. The symbolic artwork is single-colour
// currentColor, which is exactly what the tint path needs.
Item {
    id: root

    property string glyph: ""      // Material Symbols ligature, e.g. "play_arrow"
    property string breezeName: "" // icon theme name used off-Android
    property color color: Kirigami.Theme.textColor
    property real size: Kirigami.Units.iconSizes.medium

    readonly property bool useFont: Qt.platform.os === "android" && materialSymbolsFamily !== ""

    implicitWidth: size
    implicitHeight: size

    IconLabel {
        anchors.centerIn: parent
        visible: !root.useFont
        icon.name: root.breezeName
        // Tint only monochrome artwork (iconTint measures the resolved icon, see
        // src/theming/icontint.h): the tint is a SourceIn fill over the whole alpha
        // silhouette, so a duotone or colourful desktop icon would flatten into a disc.
        icon.color: iconTint.tintsIcon(root.breezeName) ? root.color : "transparent"
        icon.width: root.size
        icon.height: root.size
        spacing: 0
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
