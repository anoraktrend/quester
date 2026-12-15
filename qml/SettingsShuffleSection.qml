import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import net.helltop.quester 1.0
import org.kde.kirigami as Kirigami

// Plain ColumnLayout, not Kirigami.FormLayout: see SettingsLibrarySection.qml
// for why FormLayout spills out of its card.
ColumnLayout {
    id: root

    spacing: Kirigami.Units.smallSpacing

    Label {
        text: qsTr("Shuffle algorithm:")
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    ComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        model: [
            qsTr("Spotify-style dither"),
            qsTr("Pure random"),
            qsTr("Album interleave"),
            qsTr("GIST musical")
        ]
        currentIndex: QueueManager.shuffleAlgorithm
        onActivated: QueueManager.setShuffleAlgorithm(currentIndex)
    }

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: {
            switch (QueueManager.shuffleAlgorithm) {
            case 1:
                return qsTr("Pure random produces a uniformly shuffled track order.")
            case 2:
                return qsTr("Album interleave creates randomly sized runs up to the configured limit, switching albums whenever possible.")
            case 3:
                return qsTr("GIST compares audio features to create a musically informed order. Tracks without analyzed features use Spotify-style dither.")
            default:
                return qsTr("Spotify-style dither spreads artist and album groups with randomized spacing.")
            }
        }
    }

    Label {
        text: qsTr("Album run limit:")
        wrapMode: Text.Wrap
        visible: QueueManager.shuffleAlgorithm === 2
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    SpinBox {
        from: 1
        to: 2147483647
        editable: true
        value: QueueManager.albumInterleaveMaxRun
        visible: QueueManager.shuffleAlgorithm === 2
        onValueModified: QueueManager.setAlbumInterleaveMaxRun(value)
    }

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        visible: QueueManager.shuffleAlgorithm === 2
        text: QueueManager.albumInterleaveMaxRun === 1
              ? qsTr("Album runs contain one track. Other albums are interleaved whenever possible.")
              : qsTr("Each album run randomly contains 1 to %1 tracks. Other albums are interleaved whenever possible.").arg(QueueManager.albumInterleaveMaxRun)
    }

    Button {
        text: QueueManager.gistScanInProgress
              ? qsTr("Analyzing library…")
              : qsTr("Scan library for GIST features")
        enabled: !QueueManager.gistScanInProgress
        onClicked: QueueManager.scanGistFeatures()
    }

    ProgressBar {
        Layout.fillWidth: true
        visible: QueueManager.gistScanInProgress && QueueManager.gistScanTotal > 0
        from: 0
        to: Math.max(1, QueueManager.gistScanTotal)
        value: QueueManager.gistScanCompleted
    }

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: QueueManager.gistScanInProgress
              ? (QueueManager.gistScanTotal > 0
                 ? qsTr("Scanned %1 of %2 tracks.").arg(QueueManager.gistScanCompleted).arg(QueueManager.gistScanTotal)
                 : qsTr("Audio analysis is running in the background."))
              : qsTr("Run this scan once to analyze local library tracks. Results are saved and reused for future shuffles.")
    }
}
