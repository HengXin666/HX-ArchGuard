// Status of both halves and settings: polkit registration, guard mode (runtime switch), theme and window material.
// Codex-style inset groups (Section surface, SettingRow hairlines); every control is reachable with Tab and shows its
// focus ring. Switching to enforce still goes through its confirm dialog.
import QtQuick
import QtQuick.Layouts
import HxUi

Page {
    id: page
    readonly property var modes: ["audit", "enforce", "off"]
    title: "状态与设置"

    Section {
        title: "polkit 审批"
        surface: true
        Layout.fillWidth: true
        SettingRow {
            iconName: "shield-check"
            title: app.polkitStatus !== "" ? app.polkitStatus : "未注册"
            text: app.mock ? "演示模式: 不连 polkit" : ""
            StatusLine {
                text: app.mock ? "演示" : (app.polkitStatus !== "" ? "已注册" : "未注册")
                iconName: "circle-dot"
                tone: app.mock ? "info" : (app.polkitStatus !== "" ? "success" : "danger")
            }
        }
        SettingRow {
            divider: true
            iconName: "file-text"
            title: "用户规则"
            text: "高风险规则命中的请求永不记忆, 也不自动批准"
            Text {
                text: "~/.config/hx-polkit-agent/rules.toml"
                textFormat: Text.PlainText
                color: Theme.mutedForeground
                font.family: Theme.fontMono
                font.pixelSize: Theme.fontSmall
            }
        }
        SettingRow {
            divider: true
            iconName: "key"
            title: "密码"
            text: "Secret Service (KWallet), 只经 secret-tool 的 stdin"
        }
    }

    Section {
        title: "主目录守卫"
        surface: true
        Layout.fillWidth: true
        SettingRow {
            iconName: "folder"
            title: !guard.available ? "未运行" : guard.mode === "enforce" ? "拦截中" : guard.mode === "audit" ? "只记录" : "已关闭"
            text: guard.available ? guard.target : "polkit 审批照常工作。安装守卫: scripts/homed-install.sh (默认只记录不拦截)"
            StatusLine {
                text: !guard.available ? "未运行" : guard.mode === "enforce" ? "拦截" : guard.mode === "audit" ? "记录" : "关闭"
                tone: !guard.available ? "neutral" : guard.mode === "enforce" ? "warning" : "success"
            }
        }
        SettingRow {
            visible: guard.available
            divider: true
            iconName: "sliders-horizontal"
            title: "模式"
            text: "只改运行中的模式; 重启服务或电脑后回到 /etc/hx-archguard/homed.conf 里的模式"
            SegmentedControl {
                size: "sm"
                model: ["只记录", "拦截", "关闭"]
                currentIndex: Math.max(0, page.modes.indexOf(guard.mode))
                Accessible.name: "守卫模式"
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
    }
    Banner {
        visible: guard.available && guard.lastError !== ""
        Layout.fillWidth: true
        tone: "error"
        title: "上一次操作失败"
        text: guard.lastError
    }

    Section {
        title: "外观"
        surface: true
        Layout.fillWidth: true
        SettingRow {
            iconName: Theme.dark ? "moon" : "sun"
            title: "主题"
            text: "Ctrl+Shift+L 在浅色与深色之间切换"
            SegmentedControl {
                size: "sm"
                model: ["跟随系统", "浅色", "深色"]
                currentIndex: Math.max(0, ["system", "light", "dark"].indexOf(app.themeMode))
                Accessible.name: "主题"
                onActivated: i => app.themeMode = ["system", "light", "dark"][i]
            }
        }
        SettingRow {
            divider: true
            iconName: "layers"
            title: "窗口材质"
            text: "管理窗口侧栏的材质; 桌面合成器支持时透出模糊的桌面。审批卡片始终不透明"
            SegmentedControl {
                size: "sm"
                model: Materials.presets.map(n => Materials.label(n))
                currentIndex: Materials.current
                Accessible.name: "窗口材质"
                onActivated: i => Materials.apply(Materials.presets[i])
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
