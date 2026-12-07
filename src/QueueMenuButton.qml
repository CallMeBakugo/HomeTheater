import QtQuick
import QtQuick.Controls

WaveButton {
    id: button
    required property var record
    visible: !!record && (record.Type === "MusicAlbum" || record.Type === "Audio" || record.MediaType === "Audio")
    enabled: !playback.active || (playback.music && playback.item.Type !== "Podcast" && playback.item.Type !== "Audiobook")
    text: "⋯"
    implicitWidth: 36
    implicitHeight: 32
    leftPadding: 4
    rightPadding: 4
    Accessible.name: qsTr("Queue options for %1").arg(record?.Name || "")
    ToolTip.visible: hovered
    ToolTip.text: Accessible.name
    onClicked: actions.open()
    Menu {
        id: actions
        MenuItem {
            text: qsTr("Play next")
            onTriggered: playback.enqueue(button.record, true)
        }
        MenuItem {
            text: qsTr("Add to queue")
            onTriggered: playback.enqueue(button.record, false)
        }
    }
}
