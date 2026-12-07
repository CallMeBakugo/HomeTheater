import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: nav
    objectName: "sidebar"
    required property string section
    required property var libraryView
    signal sectionRequested(string destination)
    signal accountRequested(string destination)
    color: "#141c1c"

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 5
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: scroll.availableWidth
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
                component NavButton: WaveButton {
                    flatStyle: true
                    Layout.fillWidth: true
                    Accessible.selected: selected
                }
                NavButton {
                    objectName: "navHome"
                    text: qsTr("Home")
                    selected: nav.section === "media" && (!nav.libraryView || nav.libraryView.isHome)
                    onClicked: {
                        nav.sectionRequested("media");
                        if (nav.libraryView && !nav.libraryView.isHome)
                            nav.libraryView.go("home", qsTr("Home"));
                    }
                }
                NavButton {
                    objectName: "openPodcasts"
                    text: qsTr("Podcasts")
                    selected: nav.section === "podcasts"
                    onClicked: nav.sectionRequested("podcasts")
                }
                NavButton {
                    objectName: "openAudiobooks"
                    text: qsTr("Audiobooks")
                    selected: nav.section === "audiobooks"
                    onClicked: nav.sectionRequested("audiobooks")
                }
                Text {
                    objectName: "librariesHeading"
                    visible: api.signedIn
                    text: qsTr("LIBRARIES")
                    font.pixelSize: 10
                    font.letterSpacing: 1.6
                    font.bold: true
                    color: "#99ada3"
                    Layout.topMargin: 19
                    Layout.bottomMargin: 4
                }
                ColumnLayout {
                    objectName: "libraryLinks"
                    visible: api.signedIn
                    Layout.fillWidth: true
                    spacing: 3
                    Repeater {
                        model: nav.libraryView ? nav.libraryView.libraries : []
                        delegate: NavButton {
                            required property var modelData
                            objectName: "navLibrary_" + modelData.Id
                            text: modelData.Name
                            selected: nav.section === "media" && nav.libraryView?.route.id === modelData.Id
                            onClicked: {
                                nav.sectionRequested("media");
                                nav.libraryView.choose(modelData);
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: "#35403c"
        }
        AccountRow {
            objectName: "jellyfinAccount"
            service: "Jellyfin"
            connected: api.signedIn
            identity: connected ? [api.name, api.savedUsername].filter(Boolean).join(" · ") : ""
            endpoint: connected ? api.endpointName : ""
            onClicked: connected ? account.open() : nav.accountRequested("media")
        }
        AccountRow {
            objectName: "audiobookshelfAccount"
            service: "Audiobookshelf"
            connected: !!books.library.scope
            identity: connected ? books.library.user || "" : ""
            endpoint: connected ? books.library.base || "" : ""
            onClicked: nav.accountRequested("audiobooks")
        }
        AccountRow {
            objectName: "nextPodAccount"
            service: qsTr("NextPod sync")
            connected: !!pods.library.base && !!pods.library.user
            identity: connected ? pods.library.user : ""
            endpoint: connected ? pods.library.base : ""
            onClicked: nav.accountRequested("podcasts")
        }
    }
    Dialog {
        id: account
        objectName: "jellyfinAccountDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Account")
        width: Math.min(430, parent.width - 40)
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
}
