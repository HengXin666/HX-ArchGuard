// The password prompt of a request: small, non-modal; keyboard only after the card is clicked on Wayland
import QtQuick
import QtQuick.Layouts
import HxUi

CardSurface {
    id: card
    property var info: ({})
    readonly property var prompt: info.prompt || ({})
    readonly property bool busy: info.busy === true

    iconName: "key"
    iconColor: prompt.high ? Theme.destructive : Theme.brand
    title: prompt.title || "需要授权"
    badge: prompt.high ? "高风险" : ""
    badgeTone: "danger"
    accent: prompt.high === true
    closeTip: "稍后 (请求仍在托盘里)"

    function submit() {
        if (card.busy)
            return
        cards.act(card.cid, "submit", { password: field.text, remember: remember.checked && prompt.canRemember === true })
        field.text = ""
    }

    RequesterHead { who: info.who || ({}) }
    Text {
        text: info.message || prompt.message || ""
        color: Theme.foreground
        font.pixelSize: Theme.fontBody
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    KeyValueRow { key: "身份"; value: prompt.identity || ""; Layout.fillWidth: true }
    Text {
        visible: (prompt.error || "") !== ""
        text: prompt.error || ""
        color: Theme.destructive
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    TextField {
        id: field
        Layout.fillWidth: true
        iconName: "lock"
        enabled: !card.busy
        echoMode: prompt.echo ? TextInput.Normal : TextInput.Password
        placeholderText: (prompt.prompt || "密码").replace(/[:：]\s*$/, "")
        error: (prompt.error || "") !== ""
        Accessible.name: placeholderText
        onAccepted: card.submit()
        Keys.onEscapePressed: cards.dismiss(card.cid)
        Component.onCompleted: forceActiveFocus()
    }
    RowLayout {
        visible: prompt.canRemember === true
        Layout.fillWidth: true
        spacing: Theme.space2
        ToggleSwitch { id: remember; checked: true; Accessible.name: "记住密码" }
        Text {
            text: "记住密码 (保存在 KWallet, 之后点一下允许即可)"
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        Spinner { visible: card.busy; running: card.busy; size: 14 }
        Text {
            visible: card.busy
            text: "验证中…"
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontSmall
        }
        Item { Layout.fillWidth: true }
        Button {
            text: "拒绝"
            kind: "secondary"
            size: "sm"
            enabled: !card.busy
            onClicked: cards.act(card.cid, "cancel")
        }
        Button {
            visible: !prompt.high
            text: "授权"
            kind: "primary"
            size: "sm"
            iconName: "lock-open"
            loading: card.busy
            enabled: !card.busy && field.text.length > 0
            onClicked: card.submit()
        }
        RiskButton { // high risk: red-tinted fill so it stands out; same action
            visible: prompt.high === true
            text: "授权"
            iconName: "lock-open"
            loading: card.busy
            enabled: !card.busy && field.text.length > 0
            onClicked: card.submit()
        }
    }
}
