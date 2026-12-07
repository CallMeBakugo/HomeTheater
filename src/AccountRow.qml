import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: row
    required property string service
    required property bool connected
    required property string identity
    required property string endpoint
    readonly property string address: endpoint.replace(/^https?:\/\//i, "")
    readonly property string actionText: connected ? identity : qsTr("Sign in")
    readonly property string description: connected ? [service, identity, endpoint].filter(Boolean).join("\n") : qsTr("Sign in to %1").arg(service)

    Layout.fillWidth: true
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    leftPadding: 5
    rightPadding: 5
    topPadding: 3
    bottomPadding: 3
    hoverEnabled: true
    Accessible.name: description
    background: Rectangle {
        radius: Math.max(3, theme.radius)
        color: row.hovered || row.down ? "#26342f" : "transparent"
        border.width: row.visualFocus ? 1 : 0
        border.color: theme.accent
    }
    contentItem: ColumnLayout {
        spacing: 1
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: row.service
                textFormat: Text.PlainText
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: "#e4ebe6"
                elide: Text.ElideRight
            }
            Text {
                text: "›"
                color: "#95a69d"
                font.pixelSize: 15
            }
        }
        Text {
            Layout.fillWidth: true
            text: row.actionText
            textFormat: Text.PlainText
            color: row.connected ? "#c5d1c8" : theme.accent
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        Text {
            visible: row.connected && !!row.address
            Layout.fillWidth: true
            text: row.address
            textFormat: Text.PlainText
            color: "#a1b2a8"
            font.pixelSize: 11
            elide: Text.ElideRight
        }
    }
    ToolTip {
        visible: row.connected && row.hovered
        delay: 500
        contentItem: Label {
            text: row.description
            textFormat: Text.PlainText
        }
    }
}
