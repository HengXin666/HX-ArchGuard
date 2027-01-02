// Remembered polkit approvals ("总是允许"): only action, program and a command-line hash are stored
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    id: page
    title: "授权记忆"
    subtitle: "相同的请求 (同一动作 + 程序 + 命令行) 静默批准; 高风险请求从不记忆。文件: ~/.config/hx-polkit-agent/approvals.json"
    scrollable: false
    actions: [
        Button { text: "刷新"; iconName: "refresh-cw"; kind: "secondary"; size: "sm"; onClicked: app.reloadApprovals() },
        Button {
            text: "全部清除"; iconName: "trash-2"; kind: "danger"; size: "sm"
            enabled: app.approvals.length > 0
            onClicked: confirm.open()
        }
    ]

    EmptyState {
        visible: app.approvals.length === 0
        Layout.fillWidth: true
        iconName: "shield-check"
        title: "还没有记忆的授权"
        text: "在卡片上点「总是允许」后会出现在这里"
    }
    // the table builds a few frames after the page is up (PageHost switch first, rows next)
    Staged {
        stage: 1
        visible: app.approvals.length > 0
        Layout.fillHeight: true
        DataTable {
            rows: app.approvals
            columns: [
                { key: "action", title: "动作", flex: 2, mono: true },
                { key: "program", title: "程序 / 发起者", flex: 2, mono: true },
                { key: "cmd", title: "命令行#", width: 120, mono: true },
                { key: "uses", title: "次数", width: 76, align: "right" },
                { key: "lastUsed", title: "上次使用", width: 140 },
                { key: "revoke", icon: "trash-2", tip: "撤销", width: 44 }
            ]
            onCellAction: (row, key, data) => app.revokeApproval(data.id)
        }
    }
    ConfirmDialog {
        id: confirm
        title: "清除全部授权记忆?"
        text: "之后每个请求都要重新点允许"
        confirmText: "清除"
        danger: true
        onAccepted: app.clearApprovals()
    }
}
