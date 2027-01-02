// One card of the stack: picks the body for its kind and keeps it while the card's data changes. Arrives like HX-UI-Qt's
// NoticeCard (fade + a short drop into place) on Theme's spring tokens; reduced motion lands at once, idle costs nothing
import QtQuick
import QtQuick.Layouts
import HxUi

Item {
    id: frame
    required property int cid
    required property string kind
    required property var info
    required property bool hidden
    required property bool parked // HX-Island has it

    Layout.fillWidth: true
    implicitHeight: loader.item ? loader.item.implicitHeight : 0
    visible: !hidden && !parked
    opacity: visible ? 1 : 0
    SpringBehavior on opacity { preset: Theme.springSmooth }
    transform: Translate {
        y: frame.visible ? 0 : -Theme.space2
        SpringBehavior on y { preset: Theme.springSnappy }
    }

    Loader {
        id: loader
        width: parent.width
        sourceComponent: frame.kind === "home" ? homeBody
            : frame.kind === "password" ? passwordBody
            : frame.kind === "info" ? infoBody : polkitBody
    }
    Component { id: polkitBody; PolkitCard { cid: frame.cid; info: frame.info } }
    Component { id: passwordBody; PasswordCard { cid: frame.cid; info: frame.info } }
    Component { id: homeBody; HomeCard { cid: frame.cid; info: frame.info } }
    Component { id: infoBody; InfoCard { cid: frame.cid; info: frame.info } }
}
