// Management window: pending requests, remembered polkit approvals, home-guard rules, events and mode.
// HX-UI-Qt modern shell: AppWindow (frameless, vibrancy sidebar under the frosted / liquid materials), a quiet Sidebar,
// a flat title bar with the page as its title, PageHost for the page area (asynchronous incubation, crossfade + rise
// on render-thread animators, the last pages kept alive), Ctrl+K command palette, Ctrl+1..5 page shortcuts and a
// theme switch that plays as ThemeTransition's circular wave. Screenshots build pages synchronously and keep none.
import QtQuick
import QtQuick.Layouts
import HxUi

AppWindow {
    id: win
    property string page: "pending"
    readonly property var pages: ["pending", "approvals", "rules", "events", "guard"]
    readonly property var titles: ({ pending: "待处理", approvals: "授权记忆", rules: "主目录规则", events: "最近事件", guard: "状态与设置" })
    readonly property var groups: ({ pending: "审批", approvals: "审批", rules: "主目录守卫", events: "主目录守卫", guard: "设置" })

    function openPage(name) {
        if (pages.indexOf(name) >= 0)
            page = name
        show()
        raise()
        requestActivate()
    }
    // x / y: where the wave starts (window coordinates); none = the window centre
    function toggleTheme(x, y) {
        themeFx.run(x, y, () => app.themeMode = Theme.dark ? "light" : "dark")
    }

    width: 1080
    height: 720
    visible: false
    closeHides: true
    title: "HX ArchGuard"
    titleText: titles[page]
    titleSize: Theme.fontSmall
    titleTopMargin: Theme.titleContentOffset
    titleChip: groups[page]
    titleChipIcon: page === "guard" ? "settings" : page === "rules" || page === "events" ? "folder" : "shield"
    commandPalette: palette
    // screenshots: an opaque margin, so the software renderer leaves no stale pixels around the frame
    color: app.screenshotMode ? "#000000" : "transparent"
    titleActions: [
        TitleBarButton {
            kind: "ghost"; size: Theme.controlHeightSm; iconSize: Theme.sidebarIconSize
            iconName: "search"
            tip: "跳转与命令 (Ctrl+K)"
            Accessible.name: "跳转与命令"
            onClicked: win.openCommandPalette()
        },
        TitleBarButton {
            kind: "ghost"; size: Theme.controlHeightSm; iconSize: Theme.sidebarIconSize
            iconName: Theme.dark ? "sun" : "moon"
            tip: (Theme.dark ? "浅色" : "深色") + " (Ctrl+Shift+L)"
            Accessible.name: Theme.dark ? "切到浅色" : "切到深色"
            onClicked: { const p = mapToItem(null, width / 2, height / 2); win.toggleTheme(p.x, p.y) }
        }
    ]

    sidebar: Sidebar {
        appName: "HX ArchGuard"
        appVersion: app.version ? "v" + app.version : ""
        appIcon: "qrc:/hx-archguard/hx-archguard.png"
        paletteIcon: "search"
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

    PageHost {
        id: host
        objectName: "pageHost"
        anchors.fill: parent
        current: win.page
        order: win.pages
        asynchronous: !app.screenshotMode
        cacheSize: app.screenshotMode ? 0 : 3
        pages: ({ pending: pendingPage, approvals: approvalsPage, rules: rulesPage, events: eventsPage, guard: guardPage })
    }
    Component { id: pendingPage; PendingPage {} }
    Component { id: approvalsPage; ApprovalsPage {} }
    Component { id: rulesPage; RulesPage {} }
    Component { id: eventsPage; EventsPage {} }
    Component { id: guardPage; GuardPage {} }

    ThemeTransition { id: themeFx }
    Shortcut { sequences: ["Ctrl+Shift+L"]; onActivated: win.toggleTheme() }
    Shortcut { sequences: ["Ctrl+B"]; onActivated: win.toggleSidebar() }
    Shortcut { sequences: ["Ctrl+1"]; onActivated: win.page = win.pages[0] }
    Shortcut { sequences: ["Ctrl+2"]; onActivated: win.page = win.pages[1] }
    Shortcut { sequences: ["Ctrl+3"]; onActivated: win.page = win.pages[2] }
    Shortcut { sequences: ["Ctrl+4"]; onActivated: win.page = win.pages[3] }
    Shortcut { sequences: ["Ctrl+5"]; onActivated: win.page = win.pages[4] }

    // pages and harmless commands only: no approve / deny here, those stay on the cards and the 待处理 page
    CommandPalette {
        id: palette
        placeholderText: "搜索页面和命令…"
        model: {
            const out = win.pages.map((k, i) => ({ group: "页面", title: win.titles[k], subtitle: win.groups[k],
                                                   shortcut: "Ctrl+" + (i + 1), keywords: k, icon: ["bell", "shield-check", "list", "activity", "settings"][i],
                                                   action: () => win.page = k }))
            out.push({ group: "命令", title: "显示全部卡片", icon: "layers", keywords: "cards reshow", action: () => cards.reshowAll() })
            out.push({ group: "命令", title: "刷新守卫规则与事件", icon: "refresh-cw", keywords: "refresh guard", enabled: guard.available,
                       action: () => guard.refresh() })
            out.push({ group: "命令", title: "刷新授权记忆", icon: "refresh-cw", keywords: "refresh approvals", action: () => app.reloadApprovals() })
            out.push({ group: "命令", title: Theme.dark ? "切到浅色" : "切到深色", icon: Theme.dark ? "sun" : "moon",
                       shortcut: "Ctrl+Shift+L", keywords: "theme dark light 主题", action: () => win.toggleTheme() })
            for (const m of [["system", "跟随系统"], ["light", "浅色"], ["dark", "深色"]])
                out.push({ group: "主题", title: m[1], subtitle: app.themeMode === m[0] ? "当前" : "", icon: "palette",
                           keywords: "theme " + m[0], action: () => app.themeMode = m[0] })
            for (const name of Materials.presets)
                out.push({ group: "材质", title: Materials.label(name), subtitle: Theme.engine.presetName === name ? "当前" : "",
                           icon: "layers", keywords: "material preset 材质 " + name, action: () => Materials.apply(name) })
            return out
        }
    }
}
