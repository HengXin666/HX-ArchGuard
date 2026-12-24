// A short notice in the stack (a request timed out); leaves by itself
import QtQuick
import QtQuick.Layouts
import HxUi

CardSurface {
    id: card
    property var info: ({})
    iconName: "info"
    iconColor: Theme.info
    title: info.title || ""
    closeTip: "关闭"

    Text {
        visible: text !== ""
        text: info.message || ""
        color: Theme.mutedForeground
        font.pixelSize: Theme.fontBody
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
}
