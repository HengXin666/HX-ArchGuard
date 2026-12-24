// Card chrome shared by every side card: popover surface, header with icon, title, badge and close
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: surface
    property int cid: 0
    property string iconName: "shield"
    property color iconColor: Theme.brand
    property string title: ""
    property string badge: ""
    property string badgeTone: "neutral"
    property string closeTip: "关闭卡片 (请求仍在托盘里)"
    property bool accent: false
    default property alias content: body.data

    implicitHeight: col.implicitHeight + 2 * Theme.space4
    Accessible.role: Accessible.Dialog
    Accessible.name: title

    PopupSurface {
        anchors.fill: parent
        radius: Theme.radiusLg
        elevation: 1
    }
    Rectangle {
        visible: surface.accent
        width: 3
        radius: 2
        color: surface.iconColor
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: Theme.space3 }
    }
    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.space4 }
        spacing: Theme.space3
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Icon { name: surface.iconName; size: 18; color: surface.iconColor }
            Text {
                text: surface.title
                color: Theme.foreground
                font.pixelSize: Theme.fontLarge
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Badge { visible: surface.badge !== ""; text: surface.badge; tone: surface.badgeTone }
            IconButton {
                iconName: "x"
                size: 26
                iconSize: 14
                tip: surface.closeTip
                Accessible.name: "关闭"
                onClicked: cards.dismiss(surface.cid)
            }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: Theme.space2
        }
    }
}
