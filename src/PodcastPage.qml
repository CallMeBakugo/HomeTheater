import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

Item {
    id: page
    objectName: "podcastPage"
    property string section: win.podcastTab
    Connections {
        target: win
        function onPodcastTabChanged() {
            page.showUrl = "";
            page.section = win.podcastTab;
        }
    }
    property string showUrl: ""
    property var show: (pods.library.shows || []).find(s => s.url === showUrl) || ({})
    property string noteText: ""
    function renderNotes(value) {
        const escaped = value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
        return escaped.replace(/https?:\/\/[^\s()<>"]+/gi, u => '<a href="' + u + '">' + u + '</a>').replace(/\n/g, "<br>");
    }
    function openNotes(row) {
        if (!row)
            return;
        episode = row;
        noteText = "";
        pods.readNotes(row.id);
        notes.open();
    }
    Connections {
        target: pods
        function onNotesReady(id, body) {
            if (page.episode.id === id)
                page.noteText = body;
        }
    }
    property var episode: ({})
    readonly property bool showList: !showUrl && (section === "Shows" || section === "Archived")
    readonly property var rows: {
        if (showList)
            return (pods.library.shows || []).filter(s => s.state === (section === "Shows" ? "active" : "archived"));
        let items = pods.library.episodes || [];
        if (showUrl)
            return items.filter(e => e.feed === showUrl);
        if (section === "Queue")
            return items.filter(e => e.rank != null).sort((a, b) => a.rank - b.rank);
        if (section === "Downloads")
            return items.filter(e => e.downloaded).sort((a, b) => (a.rank ?? Infinity) - (b.rank ?? Infinity));
        const active = new Set((pods.library.shows || []).filter(s => s.state === "active").map(s => s.url));
        return items.filter(e => e.inbox && !e.played && active.has(e.feed));
    }
    function tab(name) {
        win.podcastTab = name;
        section = name;
        showUrl = "";
    }
    function account() {
        server.text = pods.library.base || "";
        user.text = pods.library.user || "";
        pass.clear();
        connectBox.open();
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: width < 700 ? 14 : 26
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            WaveButton {
                text: "‹"
                Accessible.name: qsTr("Back")
                onClicked: {
                    if (page.showUrl)
                        page.showUrl = "";
                    else
                        win.openSection("media");
                }
            }
            Label {
                text: page.showUrl ? page.show.title : qsTr("Podcasts")
                textFormat: Text.PlainText
                font.pixelSize: 28
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            WaveButton {
                text: qsTr("Add feed")
                enabled: !pods.busy
                onClicked: addBox.open()
            }
            WaveButton {
                text: "⋯"
                Accessible.name: qsTr("Podcast options")
                onClicked: options.open()
                Menu {
                    id: options
                    MenuItem {
                        text: qsTr("Now playing · Show notes")
                        enabled: playback.item.Type === "Podcast"
                        onTriggered: page.openNotes(pods.library.episodes.find(e => e.id === playback.item.Id))
                    }
                    MenuItem {
                        text: qsTr("Offline mode")
                        checkable: true
                        checked: !!pods.library.offline
                        enabled: !pods.busy
                        onTriggered: pods.run("offline", {
                            enabled: !pods.library.offline
                        })
                    }
                    MenuItem {
                        text: qsTr("Import AntennaPod database")
                        enabled: !pods.busy
                        onTriggered: historyFile.open()
                    }
                    MenuItem {
                        text: qsTr("Refresh feeds")
                        enabled: !pods.busy
                        onTriggered: pods.run("refresh")
                    }
                    MenuItem {
                        text: qsTr("Sync now")
                        enabled: !pods.busy && !!pods.library.base
                        onTriggered: pods.run("sync")
                    }
                    MenuItem {
                        text: qsTr("NextPod sync settings")
                        enabled: !pods.busy
                        onTriggered: page.account()
                    }
                    MenuItem {
                        text: qsTr("Archived shows")
                        onTriggered: page.tab("Archived")
                    }
                    MenuItem {
                        text: qsTr("Clear inbox")
                        enabled: !pods.busy
                        onTriggered: confirmClear.open()
                    }
                    MenuItem {
                        text: qsTr("Import OPML")
                        enabled: !pods.busy
                        onTriggered: picker.open()
                    }
                    MenuItem {
                        text: qsTr("Resume music queue")
                        enabled: pods.savedMusic && api.signedIn
                        onTriggered: pods.restoreMusic()
                    }
                }
            }
        }
        RowLayout {
            visible: !page.showUrl
            Repeater {
                model: [
                    {
                        key: "Inbox",
                        label: qsTr("Inbox")
                    },
                    {
                        key: "Shows",
                        label: qsTr("Shows")
                    },
                    {
                        key: "Downloads",
                        label: qsTr("Downloads")
                    },
                    {
                        key: "Queue",
                        label: qsTr("Queue")
                    }
                ]
                delegate: WaveButton {
                    required property var modelData
                    text: modelData.label
                    selected: page.section === modelData.key
                    onClicked: page.tab(modelData.key)
                }
            }
        }
        RowLayout {
            visible: !!page.showUrl
            WaveButton {
                text: page.show.auto ? qsTr("Auto-download on") : qsTr("Auto-download off")
                enabled: !pods.busy
                onClicked: pods.run("auto", {
                    url: page.showUrl,
                    enabled: !page.show.auto
                })
            }
            WaveButton {
                text: page.show.state === "archived" ? qsTr("Restore show") : qsTr("Archive show")
                enabled: !pods.busy
                onClicked: {
                    pods.run("state", {
                        url: page.showUrl,
                        state: page.show.state === "archived" ? "active" : "archived"
                    });
                    page.showUrl = "";
                }
            }
            WaveButton {
                text: qsTr("Unsubscribe")
                enabled: !pods.busy
                onClicked: {
                    pods.run("state", {
                        url: page.showUrl,
                        state: "unsubscribed"
                    });
                    page.showUrl = "";
                }
            }
        }
        RowLayout {
            visible: pods.busy || !!pods.status
            BusyIndicator {
                visible: pods.busy
                running: visible
                Layout.preferredHeight: 26
                Layout.preferredWidth: 26
            }
            Label {
                text: pods.busy ? qsTr("Updating podcasts…") : pods.status
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }
        Label {
            visible: !page.rows.length && !pods.busy
            text: page.section === "Inbox" ? qsTr("Your inbox is empty. Add a feed or sync your subscriptions from Nextcloud.") : qsTr("No items here yet.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            color: "#adbdaf"
        }
        WaveButton {
            visible: page.section === "Inbox" && !page.showUrl && !page.rows.length && !pods.library.base && !pods.busy
            text: qsTr("Connect Nextcloud")
            onClicked: page.account()
        }
        ListView {
            id: list
            objectName: "podcastList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 3
            model: page.rows
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 64
                onClicked: {
                    if (page.showList)
                        page.showUrl = modelData.url;
                    else
                        pods.play(modelData.id, page.section === "Downloads" && !page.showUrl);
                }
                contentItem: RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            text: modelData.title
                            textFormat: Text.PlainText
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: page.showList ? modelData.error || (modelData.checked ? qsTr("Checked %1").arg(new Date(modelData.checked * 1000).toLocaleString()) : qsTr("Awaiting refresh")) : [modelData.show, modelData.total ? win.clock(modelData.total) : "", modelData.played ? qsTr("Played") : modelData.pos ? qsTr("Resume at %1").arg(win.clock(modelData.pos)) : "", modelData.downloaded ? qsTr("Downloaded") : ""].filter(Boolean).join("  ·  ")
                            textFormat: Text.PlainText
                            color: "#adbdaf"
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    WaveButton {
                        objectName: "episodeOptions"
                        visible: !page.showList
                        text: "⋯"
                        Accessible.name: qsTr("Episode options")
                        onClicked: {
                            page.episode = modelData;
                            actions.open();
                        }
                        Menu {
                            id: actions
                            MenuItem {
                                objectName: "dismissEpisode"
                                text: qsTr("Remove from Inbox")
                                enabled: !pods.busy && !!page.episode.inbox && !page.episode.played
                                onTriggered: pods.run("dismiss", { id: page.episode.id })
                            }
                            MenuItem {
                                text: qsTr("Show notes")
                                onTriggered: page.openNotes(page.episode)
                            }
                            MenuItem {
                                text: qsTr("Play next")
                                enabled: !pods.busy
                                onTriggered: pods.run("queue", {
                                    id: page.episode.id,
                                    front: true
                                })
                            }
                            MenuItem {
                                text: page.episode.rank == null ? qsTr("Add to queue") : qsTr("Remove from queue")
                                enabled: !pods.busy
                                onTriggered: pods.run(page.episode.rank == null ? "queue" : "unqueue", {
                                    id: page.episode.id
                                })
                            }
                            MenuItem {
                                text: qsTr("Move up")
                                enabled: !pods.busy && page.episode.rank != null
                                onTriggered: pods.run("move", {
                                    id: page.episode.id,
                                    step: -1
                                })
                            }
                            MenuItem {
                                text: qsTr("Move down")
                                enabled: !pods.busy && page.episode.rank != null
                                onTriggered: pods.run("move", {
                                    id: page.episode.id,
                                    step: 1
                                })
                            }
                            MenuItem {
                                text: page.episode.downloaded ? qsTr("Remove download") : qsTr("Download")
                                enabled: !pods.busy
                                onTriggered: pods.run(page.episode.downloaded ? "delete" : "download", {
                                    id: page.episode.id
                                })
                            }
                            MenuItem {
                                text: page.episode.played ? qsTr("Mark unplayed") : qsTr("Mark played")
                                enabled: !pods.busy && playback.item.Id !== page.episode.id
                                onTriggered: pods.run("mark", {
                                    id: page.episode.id,
                                    played: !page.episode.played,
                                    pos: 0,
                                    total: page.episode.total
                                })
                            }
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id: notes
        anchors.centerIn: parent
        modal: true
        width: Math.min(560, page.width - 40)
        height: Math.min(440, page.height - 30)
        title: qsTr("Show notes")
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            Label {
                text: page.episode.title || ""
                textFormat: Text.PlainText
                font.bold: true
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    text: page.renderNotes(page.noteText || qsTr("No show notes available."))
                    textFormat: TextEdit.RichText
                    onLinkActivated: link => {
                        if (/^https?:\/\//i.test(link))
                            Qt.openUrlExternally(link);
                    }
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                }
            }
            WaveButton {
                visible: /^https?:\/\//i.test(page.episode.website || "")
                text: qsTr("Episode website")
                onClicked: Qt.openUrlExternally(page.episode.website)
            }
        }
    }
    Dialog {
        id: confirmClear
        anchors.centerIn: parent
        modal: true
        title: qsTr("Clear the podcast inbox?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: pods.run("clear")
    }
    Dialogs.FileDialog {
        id: historyFile
        title: qsTr("Import AntennaPod history")
        onAccepted: pods.run("antenna", {
            file: selectedFile.toString()
        })
    }
    Dialogs.FileDialog {
        id: picker
        title: qsTr("Import subscriptions")
        nameFilters: ["OPML (*.opml *.xml)", "All files (*)"]
        onAccepted: pods.run("opml", {
            file: selectedFile.toString()
        })
    }
    Dialog {
        id: addBox
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, page.width - 32)
        title: qsTr("Subscribe to a podcast")
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: ColumnLayout {
            TextField {
                id: feed
                Layout.fillWidth: true
                placeholderText: qsTr("HTTPS RSS or Atom feed URL")
            }
            TextField {
                id: feedUser
                Layout.fillWidth: true
                placeholderText: qsTr("Feed username (optional)")
            }
            TextField {
                id: feedPass
                Layout.fillWidth: true
                placeholderText: qsTr("Feed password")
                echoMode: TextInput.Password
            }
        }
        onAccepted: {
            pods.run("subscribe", {
                url: feed.text,
                username: feedUser.text,
                password: feedPass.text
            });
            feedPass.clear();
            feedUser.clear();
            feed.clear();
        }
        onRejected: {
            feedPass.clear();
            feedUser.clear();
            feed.clear();
        }
    }
    Dialog {
        id: connectBox
        objectName: "nextPodAccountDialog"
        anchors.centerIn: parent
        modal: true
        width: Math.min(460, page.width - 32)
        title: qsTr("NextPod · Nextcloud GPodderSync")
        contentItem: ColumnLayout {
            Label {
                text: qsTr("Sync subscriptions, including private feed URLs, played status and resume positions with your Nextcloud account.")
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            TextField {
                id: server
                placeholderText: qsTr("Nextcloud HTTPS base URL")
                Layout.fillWidth: true
            }
            TextField {
                id: user
                placeholderText: qsTr("Username")
                Layout.fillWidth: true
            }
            TextField {
                id: pass
                placeholderText: qsTr("Nextcloud app password")
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }
            Label {
                visible: !!pods.library.last
                text: qsTr("Last sync: %1").arg(new Date(Number(pods.library.last) * 1000).toLocaleString())
                color: "#adbdaf"
            }
            RowLayout {
                WaveButton {
                    text: qsTr("Disconnect")
                    enabled: !pods.busy
                    visible: !!pods.library.base
                    onClicked: {
                        pods.run("disconnect");
                        connectBox.close();
                    }
                }
                WaveButton {
                    text: qsTr("Cancel")
                    onClicked: connectBox.close()
                }
                WaveButton {
                    text: qsTr("Connect and sync")
                    primary: true
                    enabled: !pods.busy && !!server.text && !!user.text && !!pass.text
                    onClicked: {
                        pods.run("account", {
                            base: server.text,
                            user: user.text,
                            password: pass.text
                        });
                        connectBox.close();
                    }
                }
            }
        }
        onClosed: pass.clear()
    }
}
