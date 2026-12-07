import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

Item {
    id: page
    objectName: "bookPage"
    property bool localOnly: false
    readonly property bool connected: !!books.library.scope
    readonly property var rows: (books.library.rows || []).filter(r => (!localOnly || r.saved) && (r.title + " " + r.author + " " + r.shelf).toLowerCase().includes(search.text.toLowerCase()))
    property var removing: ({})
    function connectAccount() {
        server.text = books.library.base || "";
        username.text = books.library.user || "";
        pass.clear();
        account.open();
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: page.width < 750 ? 16 : 28
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("Audiobooks")
                font.pixelSize: 30
                font.bold: true
                Layout.fillWidth: true
            }
            WaveButton {
                visible: page.connected
                enabled: !books.busy
                text: qsTr("Sync")
                onClicked: books.run("refresh")
            }
            WaveButton {
                text: page.connected ? qsTr("Account") : qsTr("Connect Audiobookshelf")
                enabled: !books.busy
                onClicked: page.connectAccount()
            }
        }
        Label {
            visible: !page.connected
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Connect your Audiobookshelf server to browse books and sync listening positions.")
        }
        RowLayout {
            visible: page.connected
            Layout.fillWidth: true
            WaveButton {
                text: qsTr("All books")
                selected: !page.localOnly
                onClicked: page.localOnly = false
            }
            WaveButton {
                text: qsTr("On this device")
                selected: page.localOnly
                onClicked: page.localOnly = true
            }
            TextField {
                id: search
                placeholderText: qsTr("Find title or author")
                Layout.fillWidth: true
            }
        }
        RowLayout {
            visible: page.connected
            Layout.fillWidth: true
            Label {
                text: books.library.folder || qsTr("Choose where to save audiobooks.")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                Layout.fillWidth: true
                color: "#adbdaf"
            }
            WaveButton {
                text: qsTr("Download folder")
                enabled: !books.busy
                onClicked: folders.open()
            }
        }
        RowLayout {
            visible: books.busy || !!books.status
            Layout.fillWidth: true
            BusyIndicator {
                visible: books.busy
                running: visible
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
            }
            Label {
                text: books.status || qsTr("Updating audiobooks…")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
        }
        Label {
            visible: page.connected && !books.busy && !page.rows.length
            text: page.localOnly ? qsTr("No matching downloads.") : qsTr("No matching audiobooks.")
        }
        ListView {
            objectName: "bookList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: page.rows
            spacing: 5
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: 83
                color: "#1b2825"
                radius: theme.radius
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 9
                    spacing: 8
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
                            text: [modelData.author, modelData.shelf].filter(Boolean).join("  ·  ")
                            textFormat: Text.PlainText
                            color: "#b8c5be"
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: [modelData.finished ? qsTr("Finished") : modelData.position > 0 ? qsTr("Resume at %1").arg(win.clock(modelData.position)) : "", win.clock(modelData.duration), modelData.local ? qsTr("Downloaded") : modelData.saved ? qsTr("Incomplete download") : ""].filter(Boolean).join("  ·  ")
                            color: theme.accent
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    WaveButton {
                        text: modelData.finished ? qsTr("Replay") : modelData.position > 0 ? qsTr("Resume") : qsTr("Play")
                        enabled: modelData.local ? books.canPlayLocal : !books.busy
                        onClicked: books.run(modelData.local ? "localPlay" : "play", {
                            id: modelData.id
                        })
                    }
                    WaveButton {
                        text: modelData.saved ? qsTr("Remove") : qsTr("Download")
                        enabled: !books.busy && !(playback.item.Type === "Audiobook" && playback.item.Id === modelData.id && modelData.saved)
                        onClicked: {
                            if (modelData.saved) {
                                page.removing = modelData;
                                confirmation.open();
                            } else if (!books.library.folder) {
                                folders.bookId = modelData.id;
                                folders.open();
                            } else
                                books.run("download", {
                                    id: modelData.id
                                });
                        }
                    }
                }
            }
        }
    }
    Dialogs.FolderDialog {
        id: folders
        property string bookId: ""
        title: qsTr("Choose audiobook download folder")
        onAccepted: {
            books.run("folder", {
                url: selectedFolder.toString(),
                downloadId: bookId
            });
            bookId = "";
        }
        onRejected: bookId = ""
    }
    Dialog {
        id: confirmation
        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove local audiobook?")
        width: Math.min(420, page.width - 32)
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("Remove the downloaded files for %1? Your listening position is kept.").arg(page.removing.title || "")
        }
        onAccepted: books.run("remove", {
            id: page.removing.id
        })
    }
    Dialog {
        id: account
        objectName: "audiobookshelfAccountDialog"
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, page.width - 32)
        title: qsTr("Audiobookshelf account")
        contentItem: ColumnLayout {
            TextField {
                id: server
                placeholderText: qsTr("Server URL, including port or base path")
                Layout.fillWidth: true
            }
            TextField {
                id: username
                placeholderText: qsTr("Username")
                Layout.fillWidth: true
            }
            TextField {
                id: pass
                placeholderText: qsTr("Password")
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }
            RowLayout {
                WaveButton {
                    visible: page.connected
                    text: qsTr("Disconnect")
                    enabled: !books.busy
                    onClicked: {
                        books.run("disconnect");
                        account.close();
                    }
                }
                WaveButton {
                    text: qsTr("Cancel")
                    onClicked: account.close()
                }
                WaveButton {
                    text: qsTr("Connect")
                    primary: true
                    enabled: !books.busy && !!server.text && !!username.text && !!pass.text
                    onClicked: {
                        books.run("login", {
                            base: server.text,
                            user: username.text,
                            password: pass.text
                        });
                        account.close();
                    }
                }
            }
        }
        onClosed: pass.clear()
    }
}
