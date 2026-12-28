// A creation in the home root that enforce mode blocked: allow once, always, deny, never
import QtQuick
import QtQuick.Layouts
import HxUi

CardSurface {
    id: card
    property var info: ({})
    readonly property bool temporary: info.temporary === true
    readonly property bool known: info.exeKnown === true
    // the pattern "always" / "never" remember: the exact name, or the offered prefix for temp-like names
    readonly property string pattern: temporary && scope.currentIndex === 1 ? info.prefix : (info.name || "")

    iconName: "folder-plus"
    iconColor: Theme.warning
    title: "主目录新建被拦截"
    badge: (info.count || 1) > 1 ? "×" + info.count : ""
    badgeTone: "warning"
    accent: true

    RequesterHead { who: info.who || ({}) }
    Text {
        text: info.sentence || ""
        color: Theme.foreground
        font.pixelSize: Theme.fontLarge
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    KeyValueRow { key: "程序"; value: card.known ? info.exe : (info.exe + " (路径未知)"); mono: true; Layout.fillWidth: true }
    RequesterChain { who: info.who || ({}); expanded: Window.window ? Window.window.expandChains === true : false }
    Text {
        text: "这次调用已经失败 (EACCES)。「允许一次」只放行程序接下来的重试, 2 分钟内有效"
        color: Theme.textFaint
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    RowLayout {
        visible: card.temporary
        Layout.fillWidth: true
        spacing: Theme.space2
        Text { text: "记住为"; color: Theme.mutedForeground; font.pixelSize: Theme.fontSmall }
        SegmentedControl {
            id: scope
            size: "sm"
            Layout.fillWidth: true
            model: [{ text: "精确名字" }, { text: "前缀 " + (info.prefix || "") }]
            currentIndex: 1
            onActivated: i => currentIndex = i
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space1
        spacing: Theme.space1
        Button {
            text: "总是拒绝"
            kind: "ghost"
            size: "sm"
            enabled: card.known
            tip: card.known ? "记住: " + card.pattern : "程序路径未知, 不能按程序记住"
            onClicked: cards.act(card.cid, "never", card.pattern)
        }
        Item { Layout.fillWidth: true }
        Button {
            text: "拒绝"
            kind: "secondary"
            size: "sm"
            onClicked: cards.act(card.cid, "deny")
        }
        Button {
            text: "总是允许"
            kind: "soft"
            size: "sm"
            enabled: card.known
            tip: card.known ? "记住: " + card.pattern : "程序路径未知, 不能按程序记住"
            onClicked: cards.act(card.cid, "always", card.pattern)
        }
        Button {
            text: "允许一次"
            kind: "primary"
            size: "sm"
            onClicked: cards.act(card.cid, "once")
        }
    }
}
