// The confirm button of a high-risk request: HxUi's Button in its "danger" ink on the design tokens' red tint
// (Theme.destructiveSoft fill, a danger hairline) instead of the plain "danger" kind, which is red text on the same
// quiet fill as 拒绝 and did not stand out. Only the look: the card wires onClicked exactly as for the plain button.
//   RiskButton { text: "允许"; iconName: "check"; onClicked: cards.act(card.cid, "allow") }
import QtQuick
import HxUi

Button {
    id: root
    kind: "danger"
    size: "sm"
    background: Rectangle {
        readonly property color red: Theme.destructive
        radius: Theme.radiusMd
        color: Theme.destructiveSoft
        border.width: 1
        border.color: Qt.rgba(red.r, red.g, red.b, root.hovered ? 0.75 : 0.45)
        Rectangle { // hover / press: a deeper tint
            anchors.fill: parent
            radius: parent.radius
            color: Qt.rgba(parent.red.r, parent.red.g, parent.red.b, root.pressed ? 0.18 : root.hovered ? 0.09 : 0)
            Behavior on color { ColorAnimation { duration: Theme.durFast } }
        }
        Ripple { anchors.fill: parent; radius: parent.radius; control: root; color: Theme.destructive; strength: 0.16 }
        FocusRing { shown: root.visualFocus; radius: Theme.radiusMd + 3 }
    }
}
