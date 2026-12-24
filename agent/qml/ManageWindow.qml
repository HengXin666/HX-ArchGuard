// Management window: pending requests, remembered polkit approvals, home-guard rules, events and mode
import QtQuick
import QtQuick.Layouts
import HxUi

AppWindow {
    id: win
    property string page: "pending"
    readonly property var pages: ["pending", "approvals", "rules", "events", "guard"]

    function openPage(name) {
        if (pages.indexOf(name) >= 0)
            page = name
        show()
        raise()
        requestActivate()
    }

    width: 1080
    height: 720
    visible: false
    closeHides: true
    titleText: "HX ArchGuard"

    sidebar: Sidebar {
        appName: "HX ArchGuard"
        appVersion: app.version ? "v" + app.version : ""
        SidebarSection { text: "审批" }
        SidebarItem {
            text: "待处理"; iconName: "bell"; count: app.pending.length
            selected: win.page === "pending"; onClicked: win.page = "pending"
        }
        SidebarItem {
            text: "授权记忆"; iconName: "shield-check"; count: app.approvals.length
            selected: win.page === "approvals"; onClicked: win.page = "approvals"
        }
        SidebarSection { text: "主目录守卫" }
        SidebarItem {
            text: "规则"; iconName: "list"; count: guard.rules.length
            selected: win.page === "rules"; onClicked: win.page = "rules"
        }
        SidebarItem {
            text: "最近事件"; iconName: "activity"
            selected: win.page === "events"; onClicked: win.page = "events"
        }
        footer: [
            SidebarItem {
                text: "状态与设置"; iconName: "settings"
                badge: guard.available ? (guard.mode === "enforce" ? "拦截" : guard.mode === "audit" ? "记录" : guard.mode) : "未运行"
                badgeTone: guard.mode === "enforce" ? "warning" : "brand"
                selected: win.page === "guard"; onClicked: win.page = "guard"
            }
        ]
    }

    Loader {
        anchors.fill: parent
        sourceComponent: win.page === "approvals" ? approvalsPage
            : win.page === "rules" ? rulesPage
            : win.page === "events" ? eventsPage
            : win.page === "guard" ? guardPage : pendingPage
    }
    Component { id: pendingPage; PendingPage {} }
    Component { id: approvalsPage; ApprovalsPage {} }
    Component { id: rulesPage; RulesPage {} }
    Component { id: eventsPage; EventsPage {} }
    Component { id: guardPage; GuardPage {} }
}
