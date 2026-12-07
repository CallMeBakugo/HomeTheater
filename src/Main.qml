import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import HomeTheater

ApplicationWindow {
    id: win
    width: 1120
    height: 740
    minimumWidth: 580
    minimumHeight: 450
    visible: true
    title: "HomeTheater"
    color: "#101717"
    font.family: "Inter"
    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius
    property string podcastTab: "Inbox"
    property bool bookPage: false
    property bool podcastPage: false
    function openPodcasts() {
        leave();
        bookPage = false;
        podcastPage = true;
    }
    property bool viewing: false
    property bool video: playback.active && playback.item.Type !== "Audio" && playback.item.MediaType !== "Audio"
    property bool playerView: viewing && video
    property bool controls: true
    property bool full: visibility === Window.FullScreen
    function clock(seconds) {
        let n = Math.max(0, Math.floor(seconds || 0)), h = Math.floor(n / 3600), m = Math.floor(n / 60) % 60, s = n % 60;
        return (h ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(s).padStart(2, "0");
    }
    function wake() {
        controls = true;
        fade.restart();
    }
    function fullscreen() {
        if (full)
            showNormal();
        else
            showFullScreen();
        wake();
    }
    function leave() {
        if (full)
            showNormal();
        viewing = false;
        controls = true;
    }
    onVideoChanged: if (!video)
        leave()
    onActiveChanged: if (active && library.item && api.signedIn)
        library.item.refresh()
    Component.onCompleted: api.restore()
    Timer {
        id: fade
        interval: 3000
        onTriggered: if (win.playerView && !playback.paused && !transport.hovered && !tracksMenu.opened)
            win.controls = false
    }
    Shortcut {
        sequence: "Space"
        enabled: playback.active && (!win.activeFocusItem || win.activeFocusItem.echoMode === undefined)
        context: Qt.ApplicationShortcut
        onActivated: {
            playback.toggle();
            win.wake();
        }
    }
    Shortcut {
        sequence: "F"
        enabled: win.playerView
        context: Qt.ApplicationShortcut
        onActivated: win.fullscreen()
    }
    Shortcut {
        sequence: "Left"
        enabled: win.playerView
        context: Qt.ApplicationShortcut
        onActivated: {
            playback.seek(playback.position - 10);
            win.wake();
        }
    }
    Shortcut {
        sequence: "Right"
        enabled: win.playerView
        context: Qt.ApplicationShortcut
        onActivated: {
            playback.seek(playback.position + 10);
            win.wake();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: win.playerView
        context: Qt.ApplicationShortcut
        onActivated: win.full ? win.fullscreen() : win.leave()
    }
    Shortcut {
        sequence: "Ctrl+K"
        enabled: api.signedIn && !win.podcastPage && !win.bookPage
        context: Qt.ApplicationShortcut
        onActivated: {
            win.leave();
            library.item.searchFocus();
        }
    }
    Shortcut {
        sequence: "?"
        enabled: api.signedIn && (!win.activeFocusItem || win.activeFocusItem.echoMode === undefined)
        context: Qt.ApplicationShortcut
        onActivated: help.open()
    }
    Shortcut {
        sequence: "Q"
        enabled: api.signedIn && (!win.activeFocusItem || win.activeFocusItem.echoMode === undefined)
        context: Qt.ApplicationShortcut
        onActivated: Qt.quit()
    }
    footer: Rectangle {
        visible: !win.playerView
        implicitHeight: visible ? 49 : 0
        color: "#17211f"
        RowLayout {
            anchors.centerIn: parent
            spacing: 8
            WaveButton {
                text: qsTr("Media")
                selected: !win.bookPage && !win.podcastPage
                flatStyle: true
                onClicked: {
                    win.bookPage = false;
                    win.podcastPage = false;
                }
            }
            WaveButton {
                text: qsTr("Podcasts")
                selected: win.podcastPage
                flatStyle: true
                onClicked: win.openPodcasts()
            }
            WaveButton {
                objectName: "booksTab"
                text: qsTr("Audiobooks")
                selected: win.bookPage
                flatStyle: true
                onClicked: {
                    win.podcastPage = false;
                    win.bookPage = true;
                    books.openPage();
                }
            }
        }
    }
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Rectangle {
            anchors.fill: parent
            visible: win.playerView
            color: "black"
        }
        VideoSurface {
            id: surface
            objectName: "videoSurface"
            width: win.playerView ? parent.width : 2
            height: win.playerView ? parent.height : 2
            anchors.centerIn: parent
        }
        Loader {
            id: login
            active: !api.signedIn && !win.podcastPage && !win.bookPage
            anchors.fill: parent
            source: "qrc:/SignIn.qml"
        }
        Loader {
            id: library
            active: api.signedIn
            visible: active && !win.playerView && !win.podcastPage && !win.bookPage
            anchors.fill: parent
            anchors.bottomMargin: playback.active ? 108 : 0
            source: "qrc:/Library.qml"
        }
        Loader {
            active: win.podcastPage
            anchors.fill: parent
            anchors.bottomMargin: playback.active ? 108 : 0
            source: "qrc:/PodcastPage.qml"
        }
        Loader {
            active: win.bookPage
            anchors.fill: parent
            anchors.bottomMargin: playback.active ? 108 : 0
            source: "qrc:/Audiobooks.qml"
        }
        Connections {
            target: library.item
            ignoreUnknownSignals: true
            function onVideoRequested() {
                win.bookPage = false;
                win.podcastPage = false;
                win.viewing = true;
                win.wake();
            }
        }
        MouseArea {
            visible: win.playerView
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: win.controls ? Qt.ArrowCursor : Qt.BlankCursor
            onPositionChanged: win.wake()
            onClicked: {
                playback.toggle();
                win.wake();
            }
            onDoubleClicked: win.fullscreen()
        }
        RowLayout {
            visible: win.playerView && (win.controls || playback.paused)
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.margins: 16
            WaveButton {
                text: qsTr("‹  Library")
                onClicked: win.leave()
            }
        }
        Rectangle {
            id: segmentPanel
            objectName: "segmentPanel"
            readonly property bool outro: playback.segment.Type === "Outro"
            visible: win.playerView && !!playback.segment.Type
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 16
            anchors.bottomMargin: transport.visible ? transport.height + 10 : 16
            width: Math.min(parent.width - 32, segmentContent.implicitWidth + 24)
            height: segmentContent.implicitHeight + 20
            color: "#ef192622"
            radius: Math.max(3, theme.radius)
            ColumnLayout {
                id: segmentContent
                anchors.centerIn: parent
                spacing: 8
                Label {
                    visible: segmentPanel.outro && playback.hasNext
                    Layout.maximumWidth: win.width - 64
                    text: qsTr("Next: %1").arg(playback.upcoming[0]?.Name || "")
                    font.bold: true
                    elide: Text.ElideRight
                }
                RowLayout {
                    WaveButton {
                        objectName: "skipSegment"
                        text: segmentPanel.outro ? qsTr("Skip credits") : qsTr("Skip intro")
                        primary: !segmentPanel.outro || !playback.hasNext
                        onClicked: playback.skipSegment()
                    }
                    WaveButton {
                        visible: segmentPanel.outro && playback.hasNext
                        text: qsTr("Play next")
                        primary: true
                        onClicked: playback.playAfterCredits()
                    }
                    WaveButton {
                        visible: segmentPanel.outro && playback.hasNext
                        objectName: "stopAfter"
                        text: playback.stopAfter ? qsTr("Keep autoplaying") : qsTr("Stop after this episode")
                        selected: playback.stopAfter
                        onClicked: playback.stopAfter = !playback.stopAfter
                    }
                }
            }
        }
        BusyIndicator {
            anchors.centerIn: parent
            visible: playback.loading && win.playerView
            running: visible
        }
        Rectangle {
            id: transport
            property bool hovered: barHover.hovered
            visible: playback.active && (!win.playerView || win.controls || playback.paused)
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 100
            color: win.playerView ? "#e6101818" : "#1d2926"
            HoverHandler {
                id: barHover
                onHoveredChanged: if (hovered)
                    win.wake()
            }
            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                anchors.bottomMargin: 8
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        text: win.clock(playback.position)
                        font.pixelSize: 11
                    }
                    Slider {
                        id: scrub
                        Layout.fillWidth: true
                        from: 0
                        to: Math.max(1, playback.duration)
                        enabled: !playback.loading
                        Accessible.name: qsTr("Seek")
                        Binding on value {
                            when: !scrub.pressed
                            value: playback.position
                            restoreMode: Binding.RestoreNone
                        }
                        onPressedChanged: if (!pressed)
                            playback.seek(value)
                    }
                    Label {
                        text: win.clock(playback.duration)
                        font.pixelSize: 11
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Image {
                        Layout.preferredWidth: 41
                        Layout.preferredHeight: 41
                        visible: !win.playerView && status === Image.Ready
                        source: playback.active ? api.image(playback.item) : ""
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: playback.item.Name || ""
                            color: "#f1f2e7"
                            Layout.fillWidth: true
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            text: playback.loading ? qsTr("Opening stream…") : playback.item.Artists?.join(", ") || playback.item.SeriesName || ""
                            color: "#b2c0b6"
                            font.pixelSize: 12
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                    }
                    WaveButton {
                        text: playback.paused ? qsTr("Play") : qsTr("Pause")
                        primary: true
                        enabled: !playback.loading
                        onClicked: playback.toggle()
                    }
                    WaveButton {
                        visible: playback.hasNext
                        text: qsTr("Next")
                        onClicked: playback.next()
                    }
                    WaveButton {
                        visible: win.video && !win.playerView
                        text: qsTr("Watch")
                        onClicked: {
                            win.bookPage = false;
                            win.podcastPage = false;
                            win.viewing = true;
                            win.wake();
                        }
                    }
                    WaveButton {
                        visible: playback.item.Type === "Podcast"
                        text: qsTr("Podcast queue")
                        onClicked: {
                            win.podcastTab = "Queue";
                            win.openPodcasts();
                        }
                    }
                    WaveButton {
                        objectName: "showQueue"
                        visible: playback.music && playback.item.Type !== "Podcast" && playback.item.Type !== "Audiobook"
                        text: qsTr("Queue (%1)").arg(playback.upcoming.length)
                        onClicked: musicQueue.open()
                    }
                    WaveButton {
                        id: trackButton
                        visible: !playback.music || playback.tracks.filter(t => t.type === "audio").length > 1
                        text: qsTr("Tracks")
                        onClicked: tracksMenu.open()
                        Menu {
                            id: tracksMenu
                            y: -implicitHeight
                            MenuItem {
                                text: qsTr("Subtitles off")
                                onTriggered: playback.selectTrack("sub", 0)
                            }
                            Repeater {
                                model: playback.tracks
                                delegate: MenuItem {
                                    required property var modelData
                                    text: (modelData.type === "audio" ? qsTr("Audio") : qsTr("Subtitles")) + " · " + modelData.name
                                    checkable: true
                                    checked: modelData.selected
                                    onTriggered: playback.selectTrack(modelData.type, modelData.id)
                                }
                            }
                        }
                    }
                    Slider {
                        visible: win.width > 780
                        Layout.preferredWidth: 83
                        from: 0
                        to: 100
                        value: playback.volume
                        onMoved: playback.volume = value
                        Accessible.name: qsTr("Volume")
                    }
                    WaveButton {
                        visible: win.playerView
                        text: win.full ? qsTr("Window") : qsTr("Full screen")
                        onClicked: win.fullscreen()
                    }
                    WaveButton {
                        text: qsTr("Stop")
                        onClicked: {
                            playback.stop();
                            win.leave();
                        }
                    }
                }
            }
        }
        Rectangle {
            visible: playback.error.length > 0
            anchors.bottom: parent.bottom
            width: parent.width
            height: errorRow.implicitHeight + 18
            color: "#48312b"
            RowLayout {
                id: errorRow
                anchors.centerIn: parent
                width: parent.width - 28
                Label {
                    text: playback.error
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                WaveButton {
                    text: qsTr("Dismiss")
                    onClicked: playback.stop()
                }
            }
        }
    }
    QueueDrawer {
        id: musicQueue
        parent: Overlay.overlay
    }
    Dialog {
        id: help
        width: Math.min(420, win.width - 32)
        modal: true
        anchors.centerIn: parent
        title: qsTr("Keyboard shortcuts")
        standardButtons: Dialog.Close
        contentItem: Label {
            text: qsTr("Space   Play or pause\n← / →   Seek ten seconds\nF   Full screen\nEsc   Return to window or library\nCtrl+K   Search\nQ   Quit")
            lineHeight: 1.6
        }
    }
}
