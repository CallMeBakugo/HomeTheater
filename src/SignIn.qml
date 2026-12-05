import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property bool quick: true
    property bool advanced: false
    function submit() {
        api.login(address.text, lan.text, username.text, password.text, quick, remember.checked);
    }
    Rectangle {
        id: sleeve
        width: root.width > 790 ? root.width * .46 : 0
        visible: width > 0
        height: parent.height
        clip: true
        color: "#132828"
        Image {
            anchors.fill: parent
            source: "qrc:/sleeve.jpg"
            fillMode: Image.PreserveAspectCrop
        }
        Column {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: Math.max(24, sleeve.width * .08)
            spacing: 7
            Image {
                source: "qrc:/mark.svg"
                width: 45
                height: width
            }
            Text {
                text: "HomeTheater"
                font.family: "Inter"
                font.pixelSize: Math.min(68, sleeve.width * .142)
                font.weight: Font.DemiBold
                font.letterSpacing: -3
                color: "#f3f2df"
            }
            Text {
                text: qsTr("A Jellyfin player for film and music")
                font.pixelSize: 15
                color: "#adbfaf"
            }
        }
    }
    ScrollView {
        anchors.left: sleeve.right
        anchors.right: parent.right
        height: parent.height
        clip: true
        contentWidth: availableWidth
        Item {
            width: parent.width
            implicitHeight: Math.max(root.height, form.implicitHeight + 64)
            ColumnLayout {
                id: form
                width: Math.min(400, parent.width - 56)
                anchors.centerIn: parent
                spacing: 13
                Text {
                    visible: !sleeve.visible
                    text: "HomeTheater"
                    color: theme.accent
                    font.pixelSize: 18
                    font.bold: true
                }
                Text {
                    text: qsTr("Connect to Jellyfin")
                    font.pixelSize: 34
                    font.weight: Font.DemiBold
                    font.letterSpacing: -1
                    color: "#f1f2e9"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
                Text {
                    text: qsTr("Sign in to your server to watch and listen.")
                    color: "#a5b3ac"
                    font.pixelSize: 15
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.bottomMargin: 8
                }
                TextField {
                    id: address
                    objectName: "address"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Server address")
                    text: api.serverAddress
                    enabled: !api.connecting
                    selectByMouse: true
                    onAccepted: root.submit()
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    WaveButton {
                        objectName: "quickMode"
                        text: qsTr("Quick Connect")
                        selected: root.quick
                        Layout.fillWidth: true
                        enabled: !api.connecting
                        onClicked: root.quick = true
                    }
                    WaveButton {
                        objectName: "passwordMode"
                        text: qsTr("Password")
                        selected: !root.quick
                        Layout.fillWidth: true
                        enabled: !api.connecting
                        onClicked: root.quick = false
                    }
                }
                Text {
                    visible: root.quick
                    text: api.quickCode.length ? qsTr("In Jellyfin, open Quick Connect and enter this code.") : qsTr("Approve a one-time code from a device already signed in to Jellyfin.")
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 14
                    color: "#b9c6bf"
                }
                Text {
                    visible: api.quickCode.length > 0
                    text: api.quickCode
                    font.pixelSize: 36
                    font.letterSpacing: 6
                    font.bold: true
                    color: theme.accent
                }
                TextField {
                    id: username
                    objectName: "username"
                    Layout.fillWidth: true
                    visible: !root.quick
                    enabled: !api.connecting
                    text: api.savedUsername
                    placeholderText: qsTr("Username")
                    selectByMouse: true
                    onAccepted: password.forceActiveFocus()
                }
                TextField {
                    id: password
                    objectName: "password"
                    Layout.fillWidth: true
                    visible: !root.quick
                    enabled: !api.connecting
                    placeholderText: qsTr("Password")
                    echoMode: TextInput.Password
                    onAccepted: root.submit()
                }
                WaveButton {
                    objectName: "openPodcasts"
                    text: qsTr("Podcasts")
                    Layout.fillWidth: true
                    onClicked: win.openPodcasts()
                }
                CheckBox {
                    id: remember
                    objectName: "remember"
                    checked: true
                    enabled: !api.connecting
                    text: qsTr("Remember me in my desktop keyring")
                }
                WaveButton {
                    objectName: "submit"
                    text: api.connecting ? qsTr("Cancel") : root.quick ? qsTr("Get a code") : qsTr("Sign in")
                    primary: true
                    Layout.fillWidth: true
                    implicitHeight: 45
                    onClicked: api.connecting ? api.cancel() : root.submit()
                }
                WaveButton {
                    text: root.advanced ? qsTr("Hide LAN settings") : qsTr("LAN settings")
                    flatStyle: true
                    onClicked: root.advanced = !root.advanced
                }
                TextField {
                    id: lan
                    visible: root.advanced
                    Layout.fillWidth: true
                    text: api.lanAddress
                    enabled: !api.connecting
                    placeholderText: qsTr("Optional LAN URL")
                    selectByMouse: true
                }
                Text {
                    visible: root.advanced
                    text: qsTr("After the first sign-in, HomeTheater tries this address first and checks that both addresses identify the same server.")
                    color: "#a5b3ac"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                Text {
                    visible: api.notice.length > 0
                    text: api.notice
                    color: "#f6be99"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
