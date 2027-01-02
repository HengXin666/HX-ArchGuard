// Home-guard allow / deny rules (program + name pattern); any deny wins, names outside the lists are denied
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    id: page
    title: "主目录规则"
    subtitle: "程序是绝对路径或 *; 名字是精确名字, 前缀* 或 *。有拒绝命中就拒绝, 否则有允许命中才允许"
    scrollable: false
    property int decisionFilter: 0 // 0 all, 1 allow, 2 deny
    readonly property var shown: guard.rules.filter(r => decisionFilter === 0 || (decisionFilter === 1) === (r.decision === "allow"))

    actions: [
        Button { text: "刷新"; iconName: "refresh-cw"; kind: "secondary"; size: "sm"; enabled: guard.available; onClicked: guard.refresh() }
    ]

    GuardMissing { visible: !guard.available }
    Banner {
        visible: guard.available && guard.lastError !== ""
        Layout.fillWidth: true
        tone: "error"
        title: "上一次操作失败"
        text: guard.lastError
    }
    Card {
        visible: guard.available
        Layout.fillWidth: true
        padding: Theme.space4
        title: "添加规则"
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            TextField { id: exe; placeholderText: "/usr/bin/程序 或 *"; iconName: "terminal"; Layout.fillWidth: true; Accessible.name: "程序"; onAccepted: pattern.forceActiveFocus() }
            TextField { id: pattern; placeholderText: "名字, 前缀* 或 *"; iconName: "folder"; implicitWidth: 220; Accessible.name: "名字模式"; onAccepted: decision.forceActiveFocus() }
            SegmentedControl { id: decision; size: "sm"; model: ["允许", "拒绝"]; Accessible.name: "决定"; onActivated: i => currentIndex = i }
            Button {
                text: "添加"; iconName: "plus"; kind: "primary"; size: "sm"
                enabled: exe.text.length > 0 && pattern.text.length > 0
                onClicked: {
                    guard.addRule(exe.text, pattern.text, decision.currentIndex === 0 ? "allow" : "deny")
                    pattern.text = ""
                }
            }
        }
    }
    SegmentedControl {
        visible: guard.available
        size: "sm"
        model: ["全部 " + guard.rules.length, "允许", "拒绝"]
        currentIndex: page.decisionFilter
        onActivated: i => page.decisionFilter = i
    }
    // the table builds a few frames after the page is up (PageHost switch first, rows next)
    Staged {
        stage: 1
        visible: guard.available
        Layout.fillHeight: true
        DataTable {
            rows: page.shown
            columns: [
                { key: "exe", title: "程序", flex: 3, mono: true },
                { key: "pattern", title: "名字模式", flex: 2, mono: true },
                { key: "decisionText", title: "决定", width: 80, badge: (v, r) => r.decision === "allow" ? "success" : "danger" },
                { key: "id", title: "ID", width: 90, mono: true },
                { key: "remove", icon: "trash-2", tip: "删除规则", width: 44 }
            ]
            onCellAction: (row, key, data) => guard.removeRule(data.id)
        }
    }
}
