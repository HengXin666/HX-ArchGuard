// Status of both halves and settings: polkit registration, guard mode (runtime switch), theme
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    id: page
    readonly property var modes: ["audit", "enforce", "off"]
    title: "状态与设置"

    Card {
        title: "polkit 审批"
        Layout.fillWidth: true
        StatusLine {
            iconName: "shield-check"
            text: app.polkitStatus !== "" ? app.polkitStatus : "未注册"
            tone: app.mock ? "info" : (app.polkitStatus !== "" ? "success" : "danger")
        }
        KeyValueRow { key: "用户规则"; value: "~/.config/hx-polkit-agent/rules.toml"; mono: true; Layout.fillWidth: true }
        KeyValueRow { key: "密码"; value: "Secret Service (KWallet), 只经 secret-tool 的 stdin"; Layout.fillWidth: true }
    }
    Card {
        title: "主目录守卫"
        Layout.fillWidth: true
        StatusLine {
            iconName: "folder"
            text: !guard.available ? "未运行" : guard.mode === "enforce" ? "拦截中" : guard.mode === "audit" ? "只记录" : "已关闭"
            tone: !guard.available ? "neutral" : guard.mode === "enforce" ? "warning" : "success"
        }
        KeyValueRow { visible: guard.available; key: "守护目录"; value: guard.target; mono: true; Layout.fillWidth: true }
        SettingRow {
            visible: guard.available
            title: "模式"
            text: "只改运行中的模式; 重启服务或电脑后回到 /etc/hx-archguard/homed.conf 里的模式"
            SegmentedControl {
                size: "sm"
                model: ["只记录", "拦截", "关闭"]
                currentIndex: Math.max(0, page.modes.indexOf(guard.mode))
                onActivated: i => {
                    if (page.modes[i] === guard.mode)
                        return
                    if (page.modes[i] === "enforce")
                        confirmEnforce.open()
                    else
                        guard.setMode(page.modes[i])
                }
            }
        }
        Banner {
            visible: guard.available && guard.lastError !== ""
            Layout.fillWidth: true
            tone: "error"
            title: "上一次操作失败"
            text: guard.lastError
        }
    }
    Card {
        title: "外观"
        Layout.fillWidth: true
        SettingRow {
            title: "主题"
            SegmentedControl {
                size: "sm"
                model: ["跟随系统", "浅色", "深色"]
                currentIndex: Math.max(0, ["system", "light", "dark"].indexOf(app.themeMode))
                onActivated: i => app.themeMode = ["system", "light", "dark"][i]
            }
        }
    }
    ConfirmDialog {
        id: confirmEnforce
        title: "切到拦截模式?"
        text: "名单外的程序在主目录根新建文件或文件夹会直接失败, 并在屏幕角落弹出审批卡片。先在「最近事件」里确认常用程序都已加进允许名单"
        confirmText: "开始拦截"
        danger: true
        onAccepted: guard.setMode("enforce")
    }
}
