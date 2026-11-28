import QtQuick
import QtQuick.Controls

AbstractButton {
    id: tile
    required property var record
    property bool square: false
    property string subtitle: record.SeriesName || record.AlbumArtist || (record.ProductionYear ? String(record.ProductionYear) : record.Type)
    hoverEnabled: true
    Accessible.name: record.Name
    background: Rectangle {
        color: tile.hovered || tile.activeFocus ? "#26322e" : "transparent"
        radius: Math.max(3, theme.radius)
    }
    contentItem: Column {
        spacing: 7
        Item {
            width: parent.width
            height: tile.height - 50
            clip: true
            Rectangle {
                anchors.fill: parent
                color: tile.square ? "#263e3c" : "#293538"
            }
            Text {
                anchors.centerIn: parent
                text: tile.square ? "♫" : "▶"
                font.pixelSize: 34
                color: "#7e9d91"
            }
            Image {
                anchors.fill: parent
                source: api.image(tile.record)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
            }
            Rectangle {
                visible: progress > 0
                property real progress: Math.min(1, (tile.record.UserData?.PlaybackPositionTicks || 0) / (tile.record.RunTimeTicks || 1))
                anchors.bottom: parent.bottom
                width: parent.width * progress
                height: 4
                color: theme.accent
            }
        }
        Text {
            width: parent.width
            text: tile.record.Name || ""
            color: "#e9eee7"
            font.pixelSize: 14
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: tile.subtitle || ""
            color: "#99aaa2"
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }
}
