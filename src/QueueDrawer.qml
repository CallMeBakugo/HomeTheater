import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Drawer {
    id: drawer
    objectName: "queueDrawer"
    edge: Qt.RightEdge
    width: Math.min(460, parent.width)
    height: parent.height
    padding: 18
    interactive: opened
    background: Rectangle {
        color: "#17221f"
    }
    Connections {
        target: playback
        function onChanged() {
            if (!playback.music && drawer.visible)
                drawer.close();
        }
    }
    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Label {
                text: qsTr("Music queue")
                font.pixelSize: 24
                font.bold: true
                Layout.fillWidth: true
            }
            WaveButton {
                text: qsTr("Close")
                onClicked: drawer.close()
            }
        }
        Label {
            text: qsTr("Now playing")
            color: theme.accent
            font.bold: true
        }
        Label {
            text: playback.item.Name || ""
            font.pixelSize: 19
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        Label {
            text: playback.item.Artists?.join(", ") || ""
            visible: !!text
            color: "#acbbb3"
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: "#34473e"
        }
        Label {
            text: qsTr("Coming up")
            font.bold: true
            font.pixelSize: 16
        }
        Label {
            text: qsTr("No more tracks queued.")
            visible: !playback.hasNext
            color: "#acbbb3"
        }
        ListView {
            id: rows
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: playback.upcoming
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                required property int index
                width: rows.width
                height: 54
                spacing: 4
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        text: modelData.Name || ""
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: modelData.Artists?.join(", ") || modelData.Album || ""
                        color: "#a2b9aa"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                WaveButton {
                    text: "↑"
                    implicitWidth: 34
                    leftPadding: 4
                    rightPadding: 4
                    enabled: index > 0
                    Accessible.name: qsTr("Move up")
                    onClicked: playback.moveQueued(index, index - 1)
                }
                WaveButton {
                    text: "↓"
                    implicitWidth: 34
                    leftPadding: 4
                    rightPadding: 4
                    enabled: index + 1 < rows.count
                    Accessible.name: qsTr("Move down")
                    onClicked: playback.moveQueued(index, index + 1)
                }
                WaveButton {
                    text: "×"
                    implicitWidth: 34
                    leftPadding: 4
                    rightPadding: 4
                    Accessible.name: qsTr("Remove from queue")
                    onClicked: playback.removeQueued(index)
                }
            }
        }
    }
}
