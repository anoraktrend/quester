import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import net.helltop.quester 1.0
import QtQuick.Controls.impl
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    // Same rule as the settings view: Kirigami chrome (Heading) paints from
    // Kirigami.Theme, which on Android is Kirigami's stock fallback palette —
    // never the wallpaper's Material You colors — and hardcoded whites only
    // work on dark wallpapers. Use the window's SystemTheme-derived palette
    // (see main.qml) for surfaces and text instead.
    readonly property var appWindow: Kirigami.ApplicationWindow.window
    readonly property color textColor: root.appWindow ? root.appWindow.themeTextColor
                                                      : Kirigami.Theme.textColor
    readonly property color fadedTextColor: root.appWindow
        ? Qt.rgba(root.appWindow.themeTextColor.r,
                  root.appWindow.themeTextColor.g,
                  root.appWindow.themeTextColor.b, 0.6)
        : Kirigami.Theme.textColor

    // See SettingsView.qml: Kirigami's Material theme definition derives the
    // Material attached properties from these colors when it syncs a page.
    // Without the override that sync uses Kirigami's light fallback palette,
    // leaving the view's stock buttons/fields unstyled for the dark wallpaper.
    // `inherit: false` makes this item own the theme data so the overrides
    // reach the whole subtree.
    Kirigami.Theme.inherit: false
    Kirigami.Theme.backgroundColor: root.appWindow ? root.appWindow.themeBackgroundColor : "#1a1a1a"
    Kirigami.Theme.alternateBackgroundColor: root.appWindow ? root.appWindow.themeAlternateBackgroundColor : "#333333"
    Kirigami.Theme.textColor: root.appWindow ? root.appWindow.themeTextColor : "#ffffff"
    Kirigami.Theme.highlightColor: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"
    Kirigami.Theme.highlightedTextColor: root.appWindow ? root.appWindow.themeHighlightedTextColor : "#ffffff"

    Material.theme: root.appWindow && root.appWindow.themeDark ? Material.Dark : Material.Light
    Material.background: root.appWindow ? root.appWindow.themeBackgroundColor : "#1a1a1a"
    Material.foreground: root.appWindow ? root.appWindow.themeTextColor : "#ffffff"
    Material.primary: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"
    Material.accent: root.appWindow ? root.appWindow.themeHighlightColor : "#0078d4"

    component ThemedHeading: Kirigami.Heading {
        color: root.appWindow ? root.appWindow.themeTextColor : Kirigami.Theme.textColor
    }

    background: Rectangle {
        // Translucent themed surface (same treatment as the queue panel), so
        // the wallpaper hue shows through while text contrast stays correct.
        color: root.appWindow
               ? Qt.rgba(root.appWindow.themeViewBackgroundColor.r,
                         root.appWindow.themeViewBackgroundColor.g,
                         root.appWindow.themeViewBackgroundColor.b, 0.55)
               : Qt.rgba(0, 0, 0, 0.55)
    }

    property int timePeriod: 0 // 0: Weekly, 1: Monthly, 2: Yearly, 3: All Time
    property var stats: {
        if (timePeriod === 0)
            return StatisticsManager.getWeeklyStats();

        if (timePeriod === 1)
            return StatisticsManager.getMonthlyStats();

        if (timePeriod === 2)
            return StatisticsManager.getYearlyStats();

        return StatisticsManager.getAllTimeStats();
    }
    property string wrappedImagePath: ""
    property bool generatingWrapped: false
    // Lets the failure note appear only after an actual attempt, so opening the
    // page with no image does not look like an error.
    property bool hasTriedGenerate: false

    title: {
        if (timePeriod === 0)
            return qsTr("Your Week in Music");

        if (timePeriod === 1)
            return qsTr("Your Month in Music");

        if (timePeriod === 2)
            return qsTr("Your Year in Music");

        return qsTr("Your All Time Music");
    }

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

            layer.enabled: true
            layer.effect: null // clip handled by parent Rectangle
        }

        Text {
            anchors.centerIn: parent
            text: "∆"
            font.pixelSize: parent.height * 0.5
            color: root.textColor
            visible: artThumb.artUrl === "" && artThumb.artistName === "alt-J"
        }
        
        // Style icon label, not Kirigami.Icon: only QQuickIconImage applies a
        // tint, so the placeholder would otherwise sit at the artwork's own
        // currentColor (#232629) and vanish on the dark Wrapped cards.
        IconLabel {
            anchors.centerIn: parent
            icon.name: "audio-x-generic"
            icon.color: iconTint.tintsIcon("audio-x-generic") ? root.textColor : "transparent"
            icon.width: parent.width * 0.5
            icon.height: icon.width
            visible: artThumb.artUrl === "" && artThumb.artistName !== "alt-J"
            opacity: 0.4
        }
    }

    Item {
        width: parent.width
        implicitHeight: mainLayout.implicitHeight

        ColumnLayout {
            id: mainLayout

            width: Math.min(600, root.width - 40)
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            spacing: Kirigami.Units.largeSpacing

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.mediumSpacing

                Button {
                    text: qsTr("Week")
                    highlighted: timePeriod === 0
                    onClicked: root.timePeriod = 0
                    Layout.fillWidth: true
                    // Four buttons share ~320dp on a phone; Material's stock
                    // 16dp side padding leaves too little room for the labels.
                    leftPadding: Kirigami.Units.smallSpacing
                    rightPadding: Kirigami.Units.smallSpacing
                }

                Button {
                    text: qsTr("Month")
                    highlighted: timePeriod === 1
                    onClicked: root.timePeriod = 1
                    Layout.fillWidth: true
                    leftPadding: Kirigami.Units.smallSpacing
                    rightPadding: Kirigami.Units.smallSpacing
                }

                Button {
                    text: qsTr("Year")
                    highlighted: timePeriod === 2
                    onClicked: root.timePeriod = 2
                    Layout.fillWidth: true
                    leftPadding: Kirigami.Units.smallSpacing
                    rightPadding: Kirigami.Units.smallSpacing
                }

                Button {
                    text: qsTr("All")
                    highlighted: timePeriod === 3
                    onClicked: root.timePeriod = 3
                    Layout.fillWidth: true
                    leftPadding: Kirigami.Units.smallSpacing
                    rightPadding: Kirigami.Units.smallSpacing
                }

            }

            Kirigami.Card {
                Layout.fillWidth: true
                background: Rectangle {
                    color: root.appWindow ? root.appWindow.themeCardBackgroundColor
                                          : Qt.rgba(0, 0, 0, 0.3)
                    radius: 6
                }

                contentItem: ColumnLayout {
                    ThemedHeading {
                        level: 1
                        text: qsTr("Total Playtime")
                        font.bold: true
                        Layout.alignment: Qt.AlignHCenter
                    }

                    ThemedHeading {
                        level: 2
                        text: {
                            var ms = root.stats.totalMs || 0;
                            var mins = Math.floor(ms / 60000);
                            var hrs = (mins / 60).toFixed(1);
                            return hrs + qsTr(" Hours");
                        }
                        Layout.alignment: Qt.AlignHCenter
                    }

                }

            }

            Kirigami.Card {
                Layout.fillWidth: true
                background: Rectangle {
                    color: root.appWindow ? root.appWindow.themeCardBackgroundColor
                                          : Qt.rgba(0, 0, 0, 0.3)
                    radius: 6
                }

                contentItem: ColumnLayout {
                    ThemedHeading {
                        level: 1
                        text: qsTr("Total Plays")
                        Layout.alignment: Qt.AlignHCenter
                    }

                    ThemedHeading {
                        level: 2
                        text: root.stats.totalPlays || 0
                        Layout.alignment: Qt.AlignHCenter
                    }

                }

            }

            Button {
                text: generatingWrapped ? qsTr("Generating...") : qsTr("Generate Wrapped Image")
                enabled: !generatingWrapped
                Layout.fillWidth: true
                onClicked: {
                    generatingWrapped = true;
                    root.hasTriedGenerate = true;
                    var periodStr = ["weekly", "monthly", "yearly", "all"][timePeriod];
                    StatisticsManager.fetchExternalActivityData(periodStr);
                    Qt.callLater(function() {
                        wrappedImagePath = StatisticsManager.generateWrappedImage(periodStr);
                        generatingWrapped = false;
                    });
                }
            }

            Kirigami.InlineMessage {
                visible: wrappedImagePath !== ""
                text: qsTr("Saved to: ") + wrappedImagePath
                type: Kirigami.MessageType.Positive
                Layout.fillWidth: true
            }

            Kirigami.InlineMessage {
                // generateWrappedImage returns "" when the PNG could not be
                // written; without this the button just silently re-arms.
                visible: !root.generatingWrapped && root.hasTriedGenerate && root.wrappedImagePath === ""
                text: qsTr("Could not write the image to the Pictures folder.")
                type: Kirigami.MessageType.Error
                Layout.fillWidth: true
            }

            Kirigami.InlineMessage {
                // All-zero Wrapped means the play logger never fired: worth
                // saying, because "my stats are empty" reads as a broken app
                // and the fix is to leave something playing for 30 seconds.
                visible: !(root.stats.totalPlays || 0)
                text: StatisticsManager.lastfmCredentialsValid
                      ? qsTr("No listens recorded for this period yet. Quester counts a track once it has "
                             + "played for at least 30 seconds.")
                      : qsTr("No listens recorded for this period yet. Play something for at least 30 "
                             + "seconds and it will show up here.")
                type: Kirigami.MessageType.Information
                Layout.fillWidth: true
            }

            Kirigami.InlineMessage {
                // Last.fm reads are Pro-gated for the built-in API key; the
                // manager explains why, and the section would otherwise just be
                // missing with no clue.
                visible: StatisticsManager.lastfmCredentialsValid
                         && StatisticsManager.lastfmStatusMessage.length > 0
                         && !(StatisticsManager.externalActivityData || {}).lastfm
                text: StatisticsManager.lastfmStatusMessage
                type: Kirigami.MessageType.Warning
                Layout.fillWidth: true
            }

            ThemedHeading {
                level: 2
                text: qsTr("External Data")
                visible: StatisticsManager.externalActivityData !== undefined && Object.keys(StatisticsManager.externalActivityData).length > 0
            }

            ThemedHeading {
                level: 3
                text: qsTr("From ListenBrainz")
                visible: StatisticsManager.externalActivityData !== undefined && StatisticsManager.externalActivityData.listenbrainz !== undefined && StatisticsManager.externalActivityData.listenbrainz.lb_top_artists !== undefined
            }

            Repeater {
                model: StatisticsManager.externalActivityData !== undefined && StatisticsManager.externalActivityData.listenbrainz !== undefined ? StatisticsManager.externalActivityData.listenbrainz.lb_top_artists : []

                delegate: ItemDelegate {
                    width: parent.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.mediumSpacing

                        ThemedHeading {
                            level: 4
                            text: (index + 1) + "."
                            Layout.alignment: Qt.AlignTop
                        }

                        // Artist image with lazy fetch
                        ArtThumbnail {
                            id: lbArtistThumb
                            size: 40
                            circle: true
                            artUrl: StatisticsManager.artistImageUrl(modelData.name || "")
                            artistName: modelData.name || ""
                            Layout.alignment: Qt.AlignVCenter

                            Component.onCompleted: {
                                if (artUrl === "" && modelData.name) {
                                    StatisticsManager.fetchArtistImage(modelData.name, function(url) {
                                        if (url) lbArtistThumb.artUrl = url;
                                    });
                                }
                            }
                        }

                        ColumnLayout {
                            ThemedHeading {
                                level: 4
                                text: modelData.name || ""
                                font.bold: true
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                            Text {
                                text: (modelData.listen_count || 0) + " listens"
                                font.pixelSize: 12
                                color: root.fadedTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                        }

                    }

                }

            }

            ThemedHeading {
                level: 3
                text: qsTr("From Last.fm")
                Layout.topMargin: Kirigami.Units.mediumSpacing
                visible: StatisticsManager.externalActivityData !== undefined && StatisticsManager.externalActivityData.lastfm !== undefined && StatisticsManager.externalActivityData.lastfm.top_tracks !== undefined
            }

            Repeater {
                model: StatisticsManager.externalActivityData !== undefined && StatisticsManager.externalActivityData.lastfm !== undefined ? StatisticsManager.externalActivityData.lastfm.top_tracks : []

                delegate: ItemDelegate {
                    width: parent.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.mediumSpacing

                        ThemedHeading {
                            level: 4
                            text: (index + 1) + "."
                            Layout.alignment: Qt.AlignTop
                        }

                        // Artist image as track thumbnail proxy
                        ArtThumbnail {
                            id: lfmTrackThumb
                            size: 40
                            artUrl: StatisticsManager.artistImageUrl(modelData.artist || "")
                            artistName: modelData.artist || ""
                            Layout.alignment: Qt.AlignVCenter

                            Component.onCompleted: {
                                if (artUrl === "" && modelData.artist) {
                                    StatisticsManager.fetchArtistImage(modelData.artist, function(url) {
                                        if (url) lfmTrackThumb.artUrl = url;
                                    });
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true

                            Text {
                                text: modelData.title || ""
                                font.bold: true
                                color: root.textColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                            Text {
                                text: modelData.artist || ""
                                font.pixelSize: 12
                                color: root.fadedTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                        }

                        Text {
                            text: (modelData.play_count || 0) + " plays"
                            color: root.textColor
                        }

                    }

                }

            }

            ThemedHeading {
                level: 2
                text: qsTr("Top Artists")
            }

            Repeater {
                model: root.stats.topArtists || []

                delegate: ItemDelegate {
                    width: parent.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.mediumSpacing

                        ThemedHeading {
                            level: 4
                            text: (index + 1) + "."
                            Layout.minimumWidth: 28
                        }

                        // Artist portrait (circle) with lazy fetch
                        ArtThumbnail {
                            id: artistThumb
                            size: 48
                            circle: true
                            artUrl: StatisticsManager.artistImageUrl(modelData.name || "")
                            artistName: modelData.name || ""
                            Layout.alignment: Qt.AlignVCenter

                            Component.onCompleted: {
                                if (artUrl === "" && modelData.name) {
                                    StatisticsManager.fetchArtistImage(modelData.name, function(url) {
                                        if (url) artistThumb.artUrl = url;
                                    });
                                }
                            }
                        }

                        Text {
                            text: modelData.name
                            Layout.fillWidth: true
                            font.bold: true
                            color: root.textColor
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        }

                        Text {
                            text: Math.floor(modelData.ms / 60000) + "m"
                            color: root.textColor
                        }

                    }

                }

            }

            ThemedHeading {
                level: 2
                text: qsTr("Top Tracks")
                Layout.topMargin: Kirigami.Units.mediumSpacing
            }

            Repeater {
                model: root.stats.topTracks || []

                delegate: ItemDelegate {
                    width: parent.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.mediumSpacing

                        ThemedHeading {
                            level: 4
                            text: (index + 1) + "."
                            Layout.alignment: Qt.AlignTop
                            Layout.minimumWidth: 28
                        }

                        // Artist image used as track thumbnail proxy
                        ArtThumbnail {
                            id: trackThumb
                            size: 48
                            artUrl: StatisticsManager.artistImageUrl(modelData.artist || "")
                            artistName: modelData.artist || ""
                            Layout.alignment: Qt.AlignVCenter

                            Component.onCompleted: {
                                if (artUrl === "" && modelData.artist) {
                                    StatisticsManager.fetchArtistImage(modelData.artist, function(url) {
                                        if (url) trackThumb.artUrl = url;
                                    });
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true

                            Text {
                                text: modelData.title
                                font.bold: true
                                color: root.textColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                            Text {
                                text: modelData.artist
                                font.pixelSize: 12
                                color: root.fadedTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                        }

                        Text {
                            text: Math.floor(modelData.ms / 60000) + "m"
                            color: root.textColor
                        }

                    }

                }

            }

            ThemedHeading {
                level: 2
                text: qsTr("Top Albums")
                Layout.topMargin: Kirigami.Units.mediumSpacing
            }

            Repeater {
                model: root.stats.topAlbums || []

                delegate: ItemDelegate {
                    width: parent.width

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.mediumSpacing

                        ThemedHeading {
                            level: 4
                            text: (index + 1) + "."
                            Layout.minimumWidth: 28
                        }

                        // Album art thumbnail
                        ArtThumbnail {
                            id: albumThumb
                            size: 48
                            artUrl: StatisticsManager.albumArtUrl(modelData.artist || "", modelData.name || "")
                            Layout.alignment: Qt.AlignVCenter
                        }

                        ColumnLayout {
                            Layout.fillWidth: true

                            Text {
                                text: modelData.name
                                font.bold: true
                                color: root.textColor
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }

                            Text {
                                text: modelData.artist || ""
                                font.pixelSize: 12
                                color: root.fadedTextColor
                                visible: modelData.artist !== undefined && modelData.artist !== ""
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }
                        }

                        Text {
                            text: Math.floor(modelData.ms / 60000) + "m"
                            color: root.textColor
                        }

                    }

                }

            }

        }

    }

}
