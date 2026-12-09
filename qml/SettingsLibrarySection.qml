import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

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
        Kirigami.FormData.label: qsTr("Music folders:")
        text: root.watchDirs.join("; ")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Button {
        Kirigami.FormData.label: " "
        text: qsTr("Rescan Library")
        onClicked: libraryScanner.rescanAll()
    }
}
