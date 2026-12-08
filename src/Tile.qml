import QtQuick
import QtQuick.Controls

AbstractButton {
    id: tile
    required property var record
    property string displayTitle: record.Name || ""
    property string dismissLabel: ""
    signal dismissed
    property bool square: false
    property string subtitle: record.Type === "MusicArtist" ? "" : record.Type === "Episode" && record.IndexNumber !== undefined ? qsTr("S%1 · E%2").arg(record.ParentIndexNumber ?? "–").arg(record.IndexNumber) : record.SeriesName || record.AlbumArtist || (record.ProductionYear ? String(record.ProductionYear) : record.Type)
    readonly property bool watched: (record.Type === "Episode" || record.Type === "Movie") && record.UserData?.Played === true
    hoverEnabled: true
    Accessible.name: watched ? qsTr("%1, watched").arg(record.Name) : record.Name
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
            WaveButton {
                objectName: tile.dismissLabel ? "dismissOptions_" + tile.record.Id : ""
                visible: !!tile.dismissLabel
                implicitWidth: 36
                implicitHeight: 32
                leftPadding: 4
                rightPadding: 4
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
                text: "⋯"
                Accessible.name: tile.dismissLabel
                onClicked: dismissMenu.open()
                Menu {
                    id: dismissMenu
                    MenuItem {
                        objectName: "dismissAction"
                        text: tile.dismissLabel
                        onTriggered: tile.dismissed()
                    }
                }
            }
            QueueMenuButton {
                record: tile.record
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
            }
            Rectangle {
                objectName: "watchedBadge"
                visible: tile.watched
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 6
                width: 26
                height: width
                radius: width / 2
                color: "#152b22"
                border.color: theme.accent
                Text {
                    anchors.centerIn: parent
                    text: "✓"
                    font.bold: true
                    font.pixelSize: 18
                    color: theme.accent
                }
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
            text: tile.displayTitle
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
