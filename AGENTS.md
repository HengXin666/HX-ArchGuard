# AGENTS.md

- 每个源文件 ≤ 400 行; 超了就拆模块。
- 日志里绝不能出现密码、PAM 提示内容或 pkexec 命令行原文 (只记 action id、程序 basename、命令行哈希)。
- 密码只放在 Secret Service (secret-tool 的 stdin), 不写文件、不进命令行参数。
- 高风险 (rules.toml 命中) 的请求永远不能被记忆; 自动批准只来自机主写的 trust.toml 条目 (action + 发起程序规范路径 + pkexec 程序与参数 + 同 uid + 活动会话, 不能整体信任 policykit.exec 或 org.hx.archguard.*), 每次记日志; 改动 controller 时先跑相关测试。
- 核心逻辑 (controller/risk/approvals) 不导入 gi / PySide6; GI 与 Qt 只在 dbus_agent / notify_dbus / system / ui_qt / app。
- 测试: `python3 -m pytest -q` (容器里没有 polkit typelib, 用 tests/fake_gi.py)。
- 灵动岛 provider (`core/island_feed`, `sys/island_provider`, 见 docs/island.md): 岛上的 allow 只能调 `CardModel::act` (与卡片按钮同一路径), 岛输入的密码只能走 `Answer` 的管道 fd 再进 `CardModel::act(submit)`, 不进总线消息和日志; 岛没报 `input` 时高风险、别的身份、等密码的请求只能 open; 不给岛「总是允许」; 调用方检查不能放宽。
- 安装脚本必须保证: 新 agent 确认注册成功之前不 mask KDE agent; 任何失败都回滚。
- 提交: `git -c user.name=Heng_Xin -c user.email=282000500@qq.com commit --no-verify`
- 会话代理 `agent/` (C++20, Qt 6 QML): `src/core` 只依赖 QtCore, 不引入 Gui / Quick / polkit-qt6; 界面组件只用 HX-UI-Qt (`HxUi`), 颜色只用 `Theme` 令牌; 测试 `ctest` (QtTest) 与 `tests/test_agent_scripts.py`。
- 卡片上的发起者 (`core/requester`, info 的 `who`) 只用于显示: trust / approvals / risk 不能读它, 新字符串进卡片前过 `displayText`, QML 里用 `Text.PlainText`。
- 截图与手动试界面只用 `scripts/agent-shots.sh` 或 `--mock` 加隔离的 HOME / XDG 目录, 绝不在机主的真实会话或 `~/.config` 上跑。
