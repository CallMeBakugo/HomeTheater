import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

Item {
    id: lib
    objectName: "libraryView"
    property var libraries: []
    property var recent: []
    property var resumeItems: []
    property var upcomingEpisodes: []
    readonly property var nextUp: upcomingEpisodes.filter(x => !x.UserData?.PlaybackPositionTicks && !resumeItems.some(r => r.Id === x.Id))
    property int pendingHome: 0
    property var entries: []
    property var history: []
    property var route: ({
            kind: "home",
            title: qsTr("Home"),
            id: "",
            term: ""
        })
    property int serial: 0
    property string savingWatchedId: ""
    property bool busy: false
    property string issue: ""
    property var detail: ({})
    property var hero: resumeItems[0] || nextUp[0] || recent[0] || ({})
    property bool isHome: route.kind === "home"
    readonly property bool musicRoot: ["artists", "albums", "songs"].includes(route.kind)
    readonly property bool musicGrid: route.kind === "albums" || route.kind === "artists"
    readonly property bool songList: route.kind === "songs" || route.kind === "artistSongs"
    readonly property bool musicList: songList || route.kind === "tracks" || route.kind === "playlist"
    Settings {
        id: musicSettings
        category: "Music"
        property string view: "albums"
    }
    function switchMusicView(kind) {
        if (kind === route.kind)
            return;
        musicSettings.view = kind;
        go(kind, route.title, route.id, "", false);
    }
    signal videoRequested
    function go(kind, title, id = "", term = "", push = true, record = ({})) {
        if (push && route)
            history = history.concat([route]);
        route = {
            kind: kind,
            title: title,
            id: id,
            term: term,
            record: record
        };
        reload();
    }
    function back() {
        if (detailBox.visible) {
            detailBox.close();
            return;
        }
        if (!history.length)
            return;
        let list = history.slice();
        route = list.pop();
        history = list;
        reload();
    }
    function reload() {
        serial++;
        issue = "";
        entries = [];
        busy = true;
        if (isHome) {
            recent = [];
            resumeItems = [];
            upcomingEpisodes = [];
            pendingHome = 3;
            api.fetch("nextUp", "", "", serial);
            api.fetch("resume", "", "", serial);
            api.fetch("latest", "", "", serial);
        } else
            api.fetch(route.kind, route.id, route.term, serial);
    }
    function refresh() {
        ++serial;
        busy = true;
        if (isHome) {
            pendingHome = 3;
            api.fetch("nextUp", "", "", serial);
            api.fetch("resume", "", "", serial);
            api.fetch("latest", "", "", serial);
        } else {
            api.fetch(route.kind, route.id, route.term, serial);
        }
    }
    function playSeason() {
        let start = entries.findIndex(ep => !ep.UserData?.Played);
        if (start < 0)
            start = 0;
        if (entries.length)
            startVideo(entries[start], entries.slice(start + 1));
    }
    function startVideo(record, following = []) {
        playback.play(record, following);
        videoRequested();
    }
    function choose(r, i = -1) {
        if (!r || !r.Id)
            return;
        if (r.Type === "CollectionFolder") {
            let kind = ({
                    movies: "movies",
                    tvshows: "series",
                    music: musicSettings.view
                })[r.CollectionType] || "folder";
            go(kind, r.Name, r.Id);
        } else if (r.Type === "MusicArtist") {
            go("artistSongs", r.Name, route.id, r.Id);
        } else if (r.Type === "Series" || r.Type === "Season" || r.IsFolder || r.Type === "MusicAlbum" || r.Type === "Playlist") {
            go(r.Type === "MusicAlbum" ? "tracks" : r.Type === "Playlist" ? "playlist" : r.Type === "Season" ? "season" : "folder", r.Name, r.Id, "", true, r);
        } else if (r.Type === "Audio" || r.MediaType === "Audio") {
            let following = (musicList && i >= 0) ? entries.slice(i + 1).filter(x => x.Type === "Audio" || x.MediaType === "Audio") : [];
            playback.play(r, following);
        } else {
            detail = r;
            detailBox.open();
        }
    }
    function playVideo() {
        detailBox.close();
        startVideo(detail);
    }
    function searchFocus() {
        search.forceActiveFocus();
        search.selectAll();
    }
    Component.onCompleted: {
        api.fetch("libraries", "", "", -1);
        reload();
    }
    Connections {
        target: playback
        function onQueueError(reason) {
            lib.issue = reason;
        }
    }
    Connections {
        target: api
        function onProgressSaved() {
            lib.refresh();
        }
        function onWatchedResult(id, data, error) {
            lib.savingWatchedId = "";
            if (error) {
                lib.issue = error;
                return;
            }
            if (lib.detail.Id === id)
                lib.detail = Object.assign({}, lib.detail, {
                    UserData: data
                });
        }
        function onPage(id, kind, items, count, error) {
            if (id === -1) {
                if (!error)
                    lib.libraries = Array.from(items);
                else
                    lib.issue = error;
                return;
            }
            if (id !== lib.serial)
                return;
            lib.busy = lib.isHome && --lib.pendingHome > 0;
            if (error) {
                lib.issue = error;
                return;
            }
            const currentDetail = Array.from(items).find(row => row.Id === lib.detail.Id);
            if (currentDetail)
                lib.detail = currentDetail;
            if (kind === "resume")
                lib.resumeItems = Array.from(items);
            else if (kind === "nextUp")
                lib.upcomingEpisodes = Array.from(items);
            else if (kind === "latest")
                lib.recent = Array.from(items);
            else
                lib.entries = Array.from(items);
        }
    }
    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.preferredWidth: lib.width < 900 ? 158 : 196
            Layout.fillHeight: true
            color: "#141c1c"
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 7
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 9
                    Layout.bottomMargin: 24
                    spacing: 8
                    Image {
                        source: "qrc:/mark.svg"
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                    }
                    Text {
                        text: "HomeTheater"
                        Layout.fillWidth: true
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 14
                        font.pixelSize: 22
                        font.letterSpacing: -1
                        font.weight: Font.DemiBold
                        color: "#ecf0e6"
                    }
                }
                WaveButton {
                    text: qsTr("Home")
                    selected: lib.isHome
                    flatStyle: true
                    Layout.fillWidth: true
                    onClicked: lib.go("home", qsTr("Home"))
                }
                WaveButton {
                    text: qsTr("Podcasts")
                    Layout.fillWidth: true
                    onClicked: win.openPodcasts()
                }
                Text {
                    text: qsTr("LIBRARIES")
                    font.pixelSize: 10
                    font.letterSpacing: 1.6
                    font.bold: true
                    color: "#99ada3"
                    Layout.topMargin: 19
                    Layout.bottomMargin: 4
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: lib.libraries
                    spacing: 3
                    delegate: WaveButton {
                        required property var modelData
                        text: modelData.Name
                        selected: lib.route.id === modelData.Id
                        flatStyle: true
                        width: ListView.view.width
                        onClicked: lib.choose(modelData)
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: "#35403c"
                }
                Text {
                    text: api.name
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: "#d6e0d7"
                    font.weight: Font.DemiBold
                }
                Text {
                    text: api.serverAddress === api.endpointName ? api.endpointName.replace(/^https?:\/\//, "") : api.endpointName
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: "#95a69d"
                    font.pixelSize: 11
                }
                WaveButton {
                    text: qsTr("Account")
                    Layout.fillWidth: true
                    flatStyle: true
                    onClicked: account.open()
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: lib.width < 900 ? 16 : 28
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                WaveButton {
                    text: "‹"
                    Accessible.name: qsTr("Back")
                    visible: lib.history.length > 0
                    onClicked: lib.back()
                }
                Text {
                    text: lib.route.title
                    color: "#f2f2e8"
                    font.pixelSize: 30
                    font.weight: Font.DemiBold
                    font.letterSpacing: -1
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                WaveButton {
                    objectName: "playSeason"
                    visible: lib.route.kind === "season"
                    enabled: lib.entries.length > 0
                    primary: true
                    text: lib.entries.some(ep => ep.UserData?.Played || ep.UserData?.PlaybackPositionTicks) && lib.entries.some(ep => !ep.UserData?.Played) ? qsTr("Continue season") : qsTr("Play season")
                    onClicked: lib.playSeason()
                }
                TextField {
                    id: search
                    objectName: "search"
                    placeholderText: qsTr("Search library")
                    Layout.preferredWidth: Math.min(220, lib.width * .25)
                    selectByMouse: true
                    onAccepted: if (text.trim())
                        lib.go("search", qsTr("Search results"), "", text.trim())
                }
            }
            RowLayout {
                visible: lib.musicRoot
                spacing: 4
                component MusicTab: WaveButton {
                    required property string kind
                    objectName: "musicTab_" + kind
                    selected: lib.route.kind === kind
                    flatStyle: true
                    Accessible.role: Accessible.PageTab
                    Accessible.selected: selected
                    onClicked: lib.switchMusicView(kind)
                }
                MusicTab { kind: "artists"; text: qsTr("Artists") }
                MusicTab { kind: "albums"; text: qsTr("Albums") }
                MusicTab { kind: "songs"; text: qsTr("All Songs") }
            }
            RowLayout {
                visible: lib.issue.length > 0
                Layout.fillWidth: true
                Text {
                    text: lib.issue
                    wrapMode: Text.Wrap
                    color: "#efb69b"
                    Layout.fillWidth: true
                }
                WaveButton {
                    text: qsTr("Retry")
                    onClicked: {
                        api.fetch("libraries", "", "", -1);
                        lib.reload();
                    }
                }
            }
            Flickable {
                visible: lib.isHome
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                contentWidth: width
                contentHeight: homeBody.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: homeBody
                    width: parent.width
                    spacing: 17
                    Rectangle {
                        visible: !!lib.hero.Id
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(280, Math.max(184, lib.height * .36))
                        clip: true
                        color: "#213536"
                        Image {
                            anchors.fill: parent
                            source: lib.hero.Id ? (api.image(lib.hero, true) || api.image(lib.hero) || "qrc:/sleeve.jpg") : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop {
                                    position: 0
                                    color: "#f0111c1e"
                                }
                                GradientStop {
                                    position: 1
                                    color: "#35111c1e"
                                }
                            }
                        }
                        ColumnLayout {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 22
                            spacing: 8
                            Text {
                                text: lib.resumeItems.length ? qsTr("CONTINUE WATCHING") : lib.nextUp.length ? qsTr("Next Up") : qsTr("RECENTLY ADDED")
                                color: theme.accent
                                font.pixelSize: 10
                                font.bold: true
                                font.letterSpacing: 2
                            }
                            Text {
                                text: lib.hero.SeriesName || lib.hero.Name || ""
                                color: "#f4f3e7"
                                font.weight: Font.DemiBold
                                font.pixelSize: 32
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: !!text
                                text: lib.hero.SeriesName ? lib.hero.Name : lib.hero.ProductionYear ? String(lib.hero.ProductionYear) : ""
                                color: "#d8e1d8"
                                font.pixelSize: 14
                            }
                            WaveButton {
                                primary: true
                                text: lib.resumeItems.length ? qsTr("Resume") : lib.nextUp.length ? qsTr("Play episode") : qsTr("Open")
                                onClicked: {
                                    if (lib.resumeItems.length || lib.nextUp.length) {
                                        lib.startVideo(lib.hero);
                                    } else
                                        lib.choose(lib.hero);
                                }
                            }
                        }
                    }
                    Repeater {
                        model: [
                            {
                                title: qsTr("Continue watching"),
                                items: lib.resumeItems,
                                resumable: true
                            },
                            {
                                title: qsTr("Next Up"),
                                items: lib.nextUp,
                                nextUp: true
                            },
                            {
                                title: qsTr("Recently added"),
                                items: lib.recent
                            }
                        ]
                        delegate: ColumnLayout {
                            required property var modelData
                            visible: modelData.items.length > 0
                            Layout.fillWidth: true
                            spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.title
                                    color: "#e5ece2"
                                    font.pixelSize: 20
                                    font.weight: Font.DemiBold
                                    Layout.fillWidth: true
                                }
                                WaveButton {
                                    text: "‹"
                                    Accessible.name: qsTr("Scroll left")
                                    enabled: !shelf.atXBeginning
                                    onClicked: shelf.contentX = Math.max(0, shelf.contentX - shelf.width * .8)
                                }
                                WaveButton {
                                    text: "›"
                                    Accessible.name: qsTr("Scroll right")
                                    enabled: !shelf.atXEnd
                                    onClicked: shelf.contentX = Math.min(shelf.contentWidth - shelf.width, shelf.contentX + shelf.width * .8)
                                }
                            }
                            ListView {
                                id: shelf
                                property bool resumable: modelData.resumable === true
                                property bool directEpisode: modelData.nextUp === true
                                Layout.fillWidth: true
                                Layout.preferredHeight: 203
                                orientation: ListView.Horizontal
                                spacing: 11
                                clip: true
                                model: modelData.items
                                delegate: Tile {
                                    required property var modelData
                                    record: modelData
                                    width: 116
                                    height: 200
                                    canDismiss: shelf.resumable
                                    onDismissed: api.dismissResume(record)
                                    displayTitle: shelf.directEpisode ? (record.SeriesName || record.Name) : record.Name
                                    ToolTip.visible: hovered && shelf.directEpisode
                                    ToolTip.text: record.Name
                                    onClicked: shelf.directEpisode ? lib.startVideo(record) : lib.choose(record)
                                }
                            }
                        }
                    }
                    Text {
                        visible: !lib.busy && !lib.hero.Id
                        text: qsTr("Choose a library from the sidebar to start browsing.")
                        color: "#a6b7aa"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
            Text {
                visible: !lib.isHome && !lib.busy && !lib.entries.length && !lib.issue
                text: qsTr("No items found.")
                color: "#a8b7ae"
            }
            GridView {
                id: grid
                visible: !lib.isHome && !lib.musicList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: lib.entries
                cellWidth: width / Math.max(2, Math.floor(width / 149))
                cellHeight: lib.musicGrid ? cellWidth + 55 : cellWidth * 1.4 + 52
                ScrollBar.vertical: ScrollBar {}
                delegate: Tile {
                    required property var modelData
                    required property int index
                    record: modelData
                    square: lib.musicGrid
                    width: grid.cellWidth - 12
                    height: grid.cellHeight - 10
                    onClicked: lib.choose(record, index)
                }
            }
            Rectangle {
                visible: !lib.songList && lib.musicList && !!lib.route.record?.Id && lib.height > 470
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(178, Math.max(98, lib.height * .21))
                color: "#1c2b29"
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 18
                    Image {
                        Layout.preferredWidth: parent.height
                        Layout.fillHeight: true
                        source: lib.route.record?.Id ? (api.image(lib.route.record) || "qrc:/sleeve.jpg") : ""
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            text: lib.route.kind === "tracks" ? qsTr("ALBUM") : qsTr("PLAYLIST")
                            color: theme.accent
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.5
                        }
                        Text {
                            text: lib.route.record?.AlbumArtist || lib.route.record?.Name || ""
                            color: "#ecf0e5"
                            font.pixelSize: 23
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            text: [lib.route.record?.ProductionYear, qsTr("%n tracks", "", lib.entries.length)].filter(Boolean).join("  ·  ")
                            color: "#adbdaf"
                            font.pixelSize: 13
                        }
                        RowLayout {
                            QueueMenuButton {
                                record: lib.route.record || ({})
                                text: qsTr("Queue options")
                                implicitWidth: 110
                            }
                            WaveButton {
                                text: qsTr("Play from start")
                                primary: true
                                enabled: lib.entries.length > 0
                                onClicked: lib.choose(lib.entries[0], 0)
                            }
                        }
                    }
                }
            }
            ListView {
                id: trackList
                visible: !lib.isHome && lib.musicList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: lib.entries
                spacing: 4
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 55
                    onClicked: lib.choose(modelData, index)
                    contentItem: RowLayout {
                        spacing: 15
                        Text {
                            text: lib.route.kind === "songs" ? index + 1 : modelData.IndexNumber || (index + 1)
                            color: "#93a99f"
                            Layout.preferredWidth: 27
                            horizontalAlignment: Text.AlignHCenter
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: modelData.Name
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                color: "#e5ece5"
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: [modelData.Artists?.join(", "), lib.songList ? modelData.Album : ""].filter(Boolean).join("  ·  ")
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                color: "#9caf9f"
                                font.pixelSize: 12
                            }
                        }
                        Text {
                            text: win.clock((modelData.RunTimeTicks || 0) / 1e7)
                            color: "#a9b9ac"
                        }
                        QueueMenuButton {
                            record: modelData
                        }
                    }
                }
            }
            BusyIndicator {
                visible: lib.busy
                running: visible
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: 35
            }
        }
    }
    Dialog {
        id: account
        anchors.centerIn: parent
        modal: true
        title: qsTr("Account")
        width: Math.min(430, lib.width - 40)
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            Label {
                text: api.savedUsername + " · " + api.name
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label {
                text: api.endpointName
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
            }
            Label {
                text: qsTr("Streaming quality")
                Layout.topMargin: 12
            }
            ComboBox {
                Layout.fillWidth: true
                model: api.qualities
                currentIndex: api.quality
                onActivated: api.setQuality(currentIndex)
            }
            Label {
                visible: api.notice.length > 0
                text: api.notice
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            WaveButton {
                text: qsTr("Sign out")
                onClicked: {
                    account.close();
                    playback.stop();
                    api.logout();
                }
            }
        }
    }
    Dialog {
        id: detailBox
        anchors.centerIn: parent
        modal: true
        width: Math.min(560, lib.width - 45)
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 12
            Image {
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                source: lib.detail.Id ? api.image(lib.detail, true) || api.image(lib.detail) : ""
                visible: status === Image.Ready
                fillMode: Image.PreserveAspectCrop
                clip: true
            }
            Text {
                text: lib.detail.Name || ""
                color: "#edf1e6"
                font.pixelSize: 26
                font.bold: true
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            Text {
                text: [lib.detail.SeriesName, lib.detail.ProductionYear, lib.detail.RunTimeTicks ? qsTr("%1 min").arg(Math.round(lib.detail.RunTimeTicks / 6e8)) : ""].filter(Boolean).join("  ·  ")
                color: "#acbdb1"
                Layout.fillWidth: true
            }
            Text {
                text: lib.detail.Overview || ""
                color: "#d6ded5"
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                maximumLineCount: 6
                elide: Text.ElideRight
            }
            WaveButton {
                objectName: "dismissResume"
                visible: lib.isHome && lib.resumeItems.some(r => r.Id === lib.detail.Id)
                text: qsTr("Remove from Continue Watching")
                onClicked: {
                    detailBox.close();
                    api.dismissResume(lib.detail);
                }
            }
            WaveButton {
                objectName: "watchedToggle"
                visible: lib.detail.Type === "Episode" || lib.detail.Type === "Movie"
                enabled: !lib.savingWatchedId
                text: lib.detail.UserData?.Played ? qsTr("✓ Watched · Mark unwatched") : qsTr("Mark watched")
                onClicked: {
                    lib.savingWatchedId = lib.detail.Id;
                    api.setWatched(lib.detail.Id, !lib.detail.UserData?.Played);
                }
            }
            WaveButton {
                primary: true
                text: lib.detail.UserData?.PlaybackPositionTicks ? qsTr("Resume") : qsTr("Play")
                onClicked: lib.playVideo()
            }
        }
    }
}
