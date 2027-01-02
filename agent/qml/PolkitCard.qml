// A polkit request: what wants root, how risky, and allow / deny / always allow
import QtQuick
import QtQuick.Layouts
import HxUi

CardSurface {
    id: card
    property var info: ({})
    readonly property bool high: info.high === true

    iconName: high ? "triangle-alert" : "shield"
    iconColor: high ? Theme.destructive : Theme.brand
    title: info.title || "需要授权"
    badge: high ? "高风险" : ""
    badgeTone: "danger"
    accent: high

    RequesterHead { who: info.who || ({}) }
    Text {
        text: info.message || ""
        color: Theme.foreground
        font.pixelSize: Theme.fontBody
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    KeyValueRow { visible: (info.command || "") !== ""; key: "命令"; value: info.command || ""; mono: true; wrap: true; Layout.fillWidth: true }
    KeyValueRow { key: "动作"; value: info.action || ""; mono: true; Layout.fillWidth: true }
    KeyValueRow { visible: (info.identity || "") !== ""; key: "身份"; value: info.identity || ""; Layout.fillWidth: true }
    RequesterChain { who: info.who || ({}); expanded: Window.window ? Window.window.expandChains === true : false }
    Text {
        visible: card.high
        text: "高风险: " + (info.riskTitle || "") + ((info.riskReason || "") !== "" ? " · " + info.riskReason : "")
            + "\n每次都要手动确认, 不会被记住"
        color: Theme.destructive
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space1
        spacing: Theme.space2
        Item { Layout.fillWidth: true }
        Button {
            text: "拒绝"
            kind: "secondary"
            size: "sm"
            onClicked: cards.act(card.cid, "deny")
        }
        Button {
            visible: info.canAlways === true
            text: "总是允许"
            kind: "soft"
            size: "sm"
            tip: "相同的请求以后静默批准"
            onClicked: cards.act(card.cid, "always")
        }
        Button {
            visible: !card.high
            text: "允许"
            kind: "primary"
            size: "sm"
            iconName: "check"
            onClicked: cards.act(card.cid, "allow")
        }
        RiskButton { // high risk: red-tinted fill so it stands out; same action
            visible: card.high
            text: "允许"
            iconName: "check"
            onClicked: cards.act(card.cid, "allow")
        }
    }
}
