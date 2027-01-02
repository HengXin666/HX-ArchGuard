// Recent creation attempts in the home root as the daemon reports them; audit mode only lists them here
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    id: page
    title: "最近事件"
    subtitle: guard.mode === "audit" ? "只记录模式: 不拦截, 也不弹卡片; 「会被拦截」是切到拦截模式后会被拒的" : "新的在上面"
    scrollable: false
    property string query: ""
    readonly property var shown: guard.events.filter(e => query === ""
        || (e.program + " " + e.name + " " + e.exe).toLowerCase().indexOf(query.toLowerCase()) >= 0)

    actions: [
        SearchField { implicitWidth: 220; placeholderText: "程序或名字"; onTextChanged: page.query = text },
        Button { text: "刷新"; iconName: "refresh-cw"; kind: "secondary"; size: "sm"; enabled: guard.available; onClicked: guard.refresh() }
    ]

    GuardMissing { visible: !guard.available }
    EmptyState {
        visible: guard.available && page.shown.length === 0
        Layout.fillWidth: true
        iconName: "activity"
        title: "没有事件"
        text: "程序在主目录根新建文件或文件夹时会记在这里"
    }
    // the table builds a few frames after the page is up (PageHost switch first, rows next)
    Staged {
        stage: 1
        visible: guard.available && page.shown.length > 0
        Layout.fillHeight: true
        DataTable {
            rows: page.shown
            columns: [
                { key: "time", title: "时间", width: 130, mono: true },
                { key: "program", title: "程序", width: 140 },
                { key: "name", title: "名字", flex: 2, mono: true },
                { key: "op", title: "类型", width: 90 },
                { key: "verdictText", title: "结果", width: 100,
                  badge: (v, r) => r.verdict === "allowed" ? "success" : r.verdict === "denied" ? "danger" : "warning" },
                { key: "exe", title: "路径", flex: 2, mono: true }
            ]
        }
    }
}
