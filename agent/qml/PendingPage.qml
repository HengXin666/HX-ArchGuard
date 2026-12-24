// Every open request, polkit and home guard, with the same actions as its card
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    title: "待处理"
    subtitle: "关闭卡片不等于拒绝: 请求留在这里和托盘里, 5 分钟无人处理的 polkit 请求自动取消"
    actions: [
        Button { text: "显示全部卡片"; iconName: "layers"; kind: "secondary"; size: "sm"; onClicked: cards.reshowAll() }
    ]

    EmptyState {
        visible: app.pending.length === 0
        Layout.fillWidth: true
        iconName: "inbox"
        title: "没有待处理的请求"
        text: "新的授权请求和被拦截的主目录新建会出现在屏幕角落"
    }
    Repeater {
        model: app.pending
        delegate: Card {
            required property var modelData
            readonly property bool home: modelData.source === "home"
            Layout.fillWidth: true
            padding: Theme.space4
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space3
                Icon {
                    name: home ? "folder-plus" : (modelData.high ? "triangle-alert" : "shield")
                    color: home ? Theme.warning : (modelData.high ? Theme.destructive : Theme.brand)
                    size: 18
                }
                Badge { text: home ? "主目录" : "polkit"; tone: home ? "warning" : "brand" }
                Badge { visible: modelData.high === true; text: "高风险"; tone: "danger" }
                Text {
                    text: modelData.title
                    color: Theme.foreground
                    font.pixelSize: Theme.fontBody
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Button {
                    text: "显示卡片"; kind: "ghost"; size: "sm"
                    onClicked: home ? guard.reshow(modelData.cid) : polkit.reshow(modelData.id)
                }
                Button {
                    text: "拒绝"; kind: "secondary"; size: "sm"
                    onClicked: home ? guard.decide(modelData.cid, "deny") : polkit.act(modelData.id, "deny")
                }
                Button {
                    visible: !home && modelData.canAlways === true
                    text: "总是允许"; kind: "soft"; size: "sm"
                    onClicked: polkit.act(modelData.id, "always")
                }
                Button {
                    text: home ? "允许一次" : "允许"; kind: "primary"; size: "sm"
                    onClicked: home ? guard.decide(modelData.cid, "once") : polkit.act(modelData.id, "allow")
                }
            }
        }
    }
}
