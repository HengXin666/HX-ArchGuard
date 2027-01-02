// The process chain behind a request, topmost first: 「终端 Konsole › zsh › hxoa › mkdir」. Click to see every
// process with its pid, command line and working directory. Hidden when there is no chain (one process, or the
// writer already exited). Plain text throughout. The fold is keyboard-operable (Tab, Space / Enter).
//   RequesterChain { who: info.who || ({}) }
import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import HxUi

ColumnLayout {
    id: root
    property var who: ({})
    property bool expanded: false
    readonly property var nodes: who.nodes || []
    visible: (who.chain || "") !== ""
    spacing: Theme.space1
    Layout.fillWidth: true

    // the fold: a button (Tab focus, Space / Enter, focus ring), not only a tap target
    B.AbstractButton {
        id: fold
        Layout.fillWidth: true
        implicitHeight: foldRow.implicitHeight + 2
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.role: Accessible.Button
        Accessible.name: (root.expanded ? "收起进程链 " : "展开进程链 ") + (root.who.chain || "")
        onClicked: root.expanded = !root.expanded
        Keys.onReturnPressed: root.expanded = !root.expanded
        Keys.onEnterPressed: root.expanded = !root.expanded
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        contentItem: Item {}
        background: Item {}
        RowLayout {
            id: foldRow
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: Theme.space1
            Icon { name: root.expanded ? "chevron-down" : "chevron-right"; size: 14; color: fold.hovered ? Theme.foreground : Theme.mutedForeground }
            Text {
                text: root.who.chain || ""
                textFormat: Text.PlainText
                color: fold.hovered ? Theme.foreground : Theme.mutedForeground
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideMiddle
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
        }
        FocusRing { shown: fold.visualFocus; radius: Theme.radiusSm }
    }
    Repeater {
        model: root.expanded ? root.nodes : []
        delegate: ColumnLayout {
            required property var modelData
            required property int index
            spacing: 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3 + Math.min(index, 6) * 6
            Text {
                text: modelData.label + (modelData.pid ? "  " + modelData.pid : "  (将要运行)")
                textFormat: Text.PlainText
                color: Theme.foreground
                font.pixelSize: Theme.fontSmall
                font.weight: Font.Medium
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Text {
                visible: (modelData.cmd || "") !== ""
                text: modelData.cmd || ""
                textFormat: Text.PlainText
                color: Theme.mutedForeground
                font.family: Theme.fontMono
                font.pixelSize: Theme.fontCaption
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Text {
                visible: (modelData.cwd || "") !== ""
                text: "在 " + (modelData.cwd || "")
                textFormat: Text.PlainText
                color: Theme.textFaint
                font.family: Theme.fontMono
                font.pixelSize: Theme.fontCaption
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
        }
    }
}
