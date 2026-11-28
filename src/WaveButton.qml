import QtQuick
import QtQuick.Controls

Button {
    id: button
    property bool primary: false
    property bool flatStyle: false
    property bool selected: false
    implicitHeight: 38
    leftPadding: 14
    rightPadding: 14
    font.pixelSize: 14
    font.weight: Font.DemiBold
    contentItem: Text {
        text: button.text
        font: button.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: !button.enabled ? "#7a8583" : button.primary ? theme.accentForeground : "#e4ebe6"
    }
    background: Rectangle {
        radius: Math.max(3, theme.radius)
        color: !button.enabled ? "#28302f" : button.primary ? theme.accent : button.selected ? "#34453e" : button.hovered ? "#32403c" : button.flatStyle ? "transparent" : "#232d2b"
        border.width: button.activeFocus ? 2 : 0
        border.color: "#eff8ee"
    }
}
