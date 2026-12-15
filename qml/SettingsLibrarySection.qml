import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A plain ColumnLayout, not Kirigami.FormLayout: FormLayout sizes its column
// from the children's implicit widths (a wrapped Label reports its whole
// unwrapped text) while clamping its own grid to ~576px, so inside a card the
// fields spill past the card's edge. A ColumnLayout with fillWidth + minimum
// width 0 fits any card width dynamically.
ColumnLayout {
    id: root

    spacing: Kirigami.Units.smallSpacing

    Settings { id: settings }

    // QSettings may return a single string when only one directory is stored
    property var watchDirs: {
        var d = settings.value("library/watchDirectories")
        if (!d)
            d = []
        else if (!Array.isArray(d))
            d = [d]
        if (d.length === 0)
            d = [defaultMusicDir]
        return d
    }

    Label {
        text: qsTr("Music folders:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Label {
        text: root.watchDirs.join("; ")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    Button {
        text: qsTr("Rescan Library")
        onClicked: libraryScanner.rescanAll()
    }
}
