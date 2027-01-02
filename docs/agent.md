# 会话代理 hx-archguard-agent

Qt 6 QML 写的会话程序, 组件全部来自 HX-UI-Qt (QML 模块 `HxUi`, CMake FetchContent 固定 tag); 它取代 Python 版 hx-polkit-agent 的界面与 agent, 并显示主目录守卫 (hx-archguard-homed) 的审批

- 每个 polkit 授权请求变成当前屏右上角 (面板下方) 的一张侧边卡片, HX-Island 在跑时先交给岛: 允许, 拒绝, 总是允许; 不弹模态框, 不变暗, 不抢焦点
- enforce 模式下, 主目录根被拦下的每次新建也变成一张卡片: 允许一次, 总是允许, 拒绝, 总是拒绝
- 托盘图标列出所有待处理请求; 管理窗口管理 polkit 授权记忆, 主目录规则, 最近事件和守卫模式
- 守护进程不在时照常做 polkit 审批, 只是没有主目录部分

## 结构

```
polkitd ──BeginAuthentication──▶ PolkitListener (polkit-qt6 Listener, /org/hx/ArchGuardAgent)
                                   │ Controller: risk (rules.toml) + approvals.json + 保存的密码
                                   ├─ 已记忆 + 普通 + 有保存的密码 → 静默批准
                                   └─ 否则 → PolkitCards → CardModel ─▶ 侧边卡片 / 托盘 / 管理窗口
                                                └─ 允许 → 保存的密码, 没有则同一张卡片变成密码卡片
                                   PolkitQt1::Agent::Session ─▶ polkit-agent-helper-1 (PAM)

hx-archguard-homed ──system D-Bus org.hx.ArchGuard1.Home──▶ DBusGuardBackend ─▶ HomeGuard
   Event (verdict=denied) → 主目录卡片      AddRule / RemoveRule / SetMode / ListRules / RecentEvents
```

| 目录 | 内容 |
|---|---|
| `agent/src/core` | 不依赖界面的逻辑: 风险规则, 授权记忆, Controller, 卡片模型, 主目录守卫逻辑, 测试用的假对象 |
| `agent/src/sys` | polkit-qt6 listener 与会话, logind 会话查找, 守卫的 D-Bus 客户端, 灵动岛 provider, sd_notify 与每日通知 |
| `agent/src/ui` | 托盘, 卡片与 HX-UI-Qt `NoticeHost` 的胶水 (放置, 堆叠, 岛的交接), 给 QML 的 AppState |
| `agent/src/app` | main, 组装, 演示数据, 截图 |
| `agent/qml` | 卡片与管理窗口 |
| `agent/tests` | QtTest, 由 Python 版的测试移植 |

## polkit 审批

行为与 Python 版相同, 规则和数据文件也共用, 切换后记忆的授权和保存的密码照常有效:

- 风险分级读内置的 `hx_polkit_agent/data/rules.toml` (编进程序) 和 `~/.config/hx-polkit-agent/rules.toml`; 用户文件可以追加 `[[rule]]` 或 `disable = ["规则id"]`; 写坏时整份忽略, 内置规则照常生效
- 「总是允许」写进 `~/.config/hx-polkit-agent/approvals.json` (0600): 只有 action id, 程序路径, 命令行的 sha256 和时间; 相同 = 同一 action + 程序 + 命令行 (含目标用户), 没有程序的动作按 action + 发起程序
- 高风险请求永远不能被记住或自动批准, 卡片上没有「总是允许」
- 密码只放在 Secret Service (KWallet), 经 `secret-tool` 的 stdin 写入, 属性与 Python 版相同
- 保存的密码被拒 (例如改过密码) 时删掉并改为询问; 卡片上连续 3 次密码错误放弃本次请求
- 别的身份 (例如只能用 root 密码) 一律走卡片, 不保存那个密码
- 5 分钟无人处理的请求自动取消, 卡片栈里留一条提示
- 关闭卡片不等于拒绝: 请求仍在托盘和管理窗口的「待处理」里, 可以重新显示卡片
- 日志 (`journalctl --user -u hx-archguard-agent`) 只有 action id, 程序 basename 和命令行哈希, 从不含密码, PAM 提示或命令行原文

polkit-qt6 的 `cancelAuthentication()` 不带 cookie, 但 polkitd 发来的 `CancelAuthentication(cookie)` 带着: `sys/cancel_tap` 在 polkit-agent-1 共用的系统总线连接上挂一个 GDBus filter, 在 GLib 分发这次调用之前记下 cookie, 于是同时有多个待处理请求时也只结束被取消的那个。filter 没装上时退回旧办法: 结束发起进程 (`polkit.subject-pid` / `polkit.caller-pid`) 已经退出的请求; 只有一个待处理请求时就结束它; 分不清时交给 5 分钟超时

## 主目录审批

守护进程出现时 (启动或重启) 调用 `RegisterAgent`, 每条 `denied` 事件都回 `AckEvent`; 没有登记的代理或应答超时, 守护进程把 enforce 退回 audit, 见 [homed-enforce.md](homed-enforce.md)

只处理守护进程的 `Event` 信号, 按 verdict 区分:

| verdict | 处理 |
|---|---|
| `denied` (enforce) | 弹卡片; 同一程序 + 名字的重复事件合进同一张卡片 (显示次数); 已有拒绝规则命中的不弹 |
| `would-deny` (audit) | 不弹卡片, 只进「最近事件」 |
| `allowed` | 只进「最近事件」; 若是「允许一次」的重试, 立即收回那条临时规则 |

卡片的四个按钮:

- 允许一次: 加一条 `程序 + 精确名字` 的 allow 规则, 程序重试成功或 2 分钟后删掉; 这次调用已经失败 (`EACCES`), 要等程序自己重试; 卡片上写明了这一点
- 总是允许 / 总是拒绝: 加 `程序 + 名字` 规则; 名字像临时文件或锁文件时 (`.goutputstream-XXXX`, `x.lock`, `a.json.tmp.4f2a9c`, `notes~` 等), 卡片提供「精确名字 / 前缀」二选一, 默认前缀 (如 `.goutputstream-*`, 前缀最多 32 字节)
- 拒绝: 只关掉卡片, 不加规则
- 程序路径未知 (守护进程报 `?名字`) 时不能按程序记住, 只能允许一次 (临时规则的程序是 `*`) 或拒绝

10 分钟没处理的主目录卡片自动收起, 事件留在列表里; 改动类方法走 polkit 动作 `org.hx.archguard.manage` (要管理员认证, 保留 5 分钟; agent 按高风险处理, 卡片上没有「总是允许」); 所有 D-Bus 调用都是异步的, 因为守护进程可能回头找本 agent 做 polkit 认证

管理窗口的「状态与设置」可以切换守卫模式; 切到拦截前有确认; `SetMode` 只改运行中的模式, 重启服务后回到 `homed.conf`

## 谁在要权限

每张 polkit 卡片, 密码卡片和主目录卡片的第一块是发起者 (`core/requester`, 卡片 info 的 `who`), 按这个顺序, 解析不出来的格子不显示:

1. 名字和图标: 从发起进程往上找第一个「有主」的进程。桌面应用按 `/proc/<pid>/exe` 的规范路径对 `.desktop` 的 Exec / TryExec, 名字取 `Name[zh_CN]` (然后 `Name[zh]`, 只有地区名时取第一个 `Name[zh_*]`, 最后 `Name`); AppImage 看 `$APPIMAGE` 和 `/tmp/.mount_*` 里的 .desktop; Flatpak / Snap 看 cgroup; 终端里的 shell 显示成「终端 Konsole」; Claude Code, Codex, hxoa 等 CLI agent 按进程名 (node 跑的看脚本名); 都没有时用 systemd --user 单元的 Description, 或进程所在 `app-<id>.scope` 的应用
2. 进程名和 pid (名字之外再显示, 包名记不住)
3. desktop id, Flatpak / Snap id, AppImage 文件名或单元名, 小字
4. 要做的事: polkit 的说明, 命令行 (pkexec 时是将以 root 运行的那条), action id
5. 进程链「终端 Konsole › zsh › hxoa › pkexec › mkdir」, 超过 5 节时中间省略; 点开看每个进程的 pid, 命令行和工作目录

- 链从发起进程往上读, 到 systemd --user, 桌面外壳 (plasmashell, kwin, krunner 等), 登录管理器或别的用户的进程为止; 别的用户的进程什么都不读
- 只用于显示: trust.toml, 授权记忆, 风险分级都不读它; 名字来自发起者自己能写的文件和进程, 同一用户下的程序可以随便起名
- 很容易伪造的标「未验证」并写原因: `/tmp/.mount_*` 或 `$APPIMAGE` 来的 AppImage, 程序在 /tmp, /var/tmp, /dev/shm, /run/user 或只在内存里, 程序文件已删除, 只按 cgroup 名推断的应用
- 所有字符串在进卡片前清洗 (`displayText`): 控制字符写成 `\xNN`, 双向控制符和零宽字符写成 `<U+XXXX>`, 空白合并, 过长的中间省略; QML 里一律 `Text.PlainText`
- 主目录卡片按事件的 pid 读; 写入被拒后进程往往已经退出 (例如 `mkdir`), 这时只有事件给的程序和进程名, 没有链; pid 已被别的程序复用 (exe 对不上) 时同样不读链
- 截图: `scripts/agent-shots.sh` 的 `*-07-chain.png` 把每张卡片的进程链展开; 演示图标在 `agent/shots/share`

## 灵动岛

待处理的侧边卡片同时出现在 HX-Island 上 (会话总线 `org.hx.Island1.Provider.archguard`, 默认开, `[island] enabled=false` 关掉); 岛上的允许 / 拒绝调用的就是侧边卡片按钮的 `CardModel::act`, 高风险, 别的身份和等密码的请求在岛上只能拒绝或打开 ArchGuard 的卡片。见 [island.md](island.md)

## 界面

- 卡片窗口由 HX-UI-Qt 的 `NoticeHost` 放置: 每次出现时选用户正在用的屏 (活动窗口所在屏, 否则光标所在屏, 否则主屏; Wayland 下由合成器的活动输出决定), 放在右上角 (`[cards] corner` 可改), 在可用区域内, 也就是面板下方 (面板在哪条边都避开), 出现后不跟着光标跳屏; 屏幕增减, 分辨率或缩放变化时重新放置, 所在屏被拔掉就换屏重新显示。Wayland 下是 layer-shell 表面 (HX-UI-Qt 编译时找到 layer-shell-qt), 锚在角上, 排除区 0 (合成器让它避开面板), `KeyboardInteractivityOnDemand`: 不抢焦点, 点一下卡片才接收键盘输入, 只有密码卡片出现时主动要焦点; 没有 layer-shell (X11 等) 时是不接受焦点的无边框工具窗口。卡片从角上往下排, 旧卡片不动, 新卡片排在下面, 太多时滚动。HX-Island 在跑时卡片先交给岛, 见 [island.md](island.md) 的「交接」
- 卡片栈按内容决定高度, 最新的在最下面; 超过屏幕 85% 时滚动
- 管理窗口是 `AppWindow`, 关闭只是隐藏; 页面: 待处理, 授权记忆, 主目录规则 (增删, 按允许 / 拒绝筛选), 最近事件 (搜索), 状态与设置 (polkit 注册状态, 守卫模式, 主题)
- 颜色, 圆角, 间距只用 `Theme` 令牌; 亮暗主题都有; 按钮都能 Tab 到并带焦点环; 减弱动效 (`HXUI_REDUCED_MOTION=1` 或 KDE 动画速度为 0) 时直接落到终态
- 每天第一次启动时发一条桌面通知说明 agent 在运行 (`--no-notice` 关闭; 记录在 `~/.local/state/hx-archguard/notice`)

## 安装与切换

依赖 (Arch): `qt6-base`, `qt6-declarative`, `polkit-qt6`, `libsecret`, 可选 `layer-shell-qt`; 编译要 `cmake`, `ninja`, 网络 (FetchContent 取 HX-UI-Qt, 或 `HXUI_SRC=/path/to/HX-UI-Qt`)

```bash
scripts/agent-install.sh              # 装到 ~/.local/lib/hx-archguard
scripts/agent-install.sh --system     # 装到 /usr/lib/hx-archguard (sudo)
```

不在本机编译时, 用 CI (`.github/workflows/agent.yml`, Arch 容器编译并跑 ctest) 的产物. 发版: 改 `agent/CMakeLists.txt` 的 `project(VERSION)` 并写 `CHANGELOG.md`, 合并后推 `agent-v<版本>` 标签, 工作流把二进制, `BUILT-AGAINST` 与 `SHA256SUMS` 发到该 Release:

```bash
gh release download agent-v0.4.0 -R HengXin666/HX-ArchGuard -D /tmp/hxag-ci
(cd /tmp/hxag-ci && sha256sum -c SHA256SUMS)
chmod +x /tmp/hxag-ci/hx-archguard-agent
HX_SKIP_BUILD=1 HX_AGENT_BIN=/tmp/hxag-ci/hx-archguard-agent scripts/agent-install.sh
```

或者某次运行的产物:

```bash
gh run download -R HengXin666/HX-ArchGuard -n hx-archguard-agent -D /tmp/hxag-ci
chmod +x /tmp/hxag-ci/hx-archguard-agent
HX_SKIP_BUILD=1 HX_AGENT_BIN=/tmp/hxag-ci/hx-archguard-agent scripts/agent-install.sh
```

产物链接机主同版本的 Qt 与 polkit-qt6 (见产物里的 `BUILT-AGAINST`); Qt 升级后重跑 CI 再装

1. 编译到 `/tmp/hxag-build` (nice, `-j8`), 跑 ctest, `hx-archguard-agent --check`; 任何一步失败都不改动系统 (`HX_SKIP_BUILD=1` 时只跳过编译与 ctest)
2. 安装程序, 用户单元 `hx-archguard-agent.service` (graphical-session.target, Type=notify) 与 `hx-archguard-agent-fallback.service`; 应用图标 (Q 版看板娘, `data/hx-archguard.png`) 装到 `~/.local/share/icons/hicolor/256x256/apps/hx-archguard.png`, 两个 desktop 文件都用 `Icon=hx-archguard`, 托盘仍用单色主题图标 (面板尺寸下清楚, 并区分有无待处理请求)
3. 停掉正在运行的 hx-polkit-agent / KDE agent, 启动新的 (本 agent 已在跑时 restart), 15 秒内确认: 服务 active, 日志有 `REGISTERED hx-archguard-agent for session …` (polkitd 经系统总线接受注册后才打印)
4. 确认成功后才 `mask --now plasma-polkit-agent`, 停用 hx-polkit-agent, 启用新的; 失败则回滚: 原来在跑的是本 agent 就换回上一版二进制再启动, 是 hx-polkit-agent 就重新启动它, 否则 unmask 并启动 KDE agent

运行中 60 秒内崩溃 5 次时, `OnFailure=` 触发 fallback 单元 unmask 并启动 KDE agent, 并发一条通知

卸载:

```bash
~/.local/lib/hx-archguard/agent-uninstall.sh              # 恢复 KDE agent
~/.local/lib/hx-archguard/agent-uninstall.sh --to-python  # 改回 hx-polkit-agent
```

手动恢复 (任何情况下都可用):

```bash
systemctl --user disable --now hx-archguard-agent.service
systemctl --user unmask plasma-polkit-agent.service
systemctl --user start plasma-polkit-agent.service
```

## 命令行

```bash
hx-archguard-agent                     # 正常运行 (由 systemd 用户单元启动)
hx-archguard-agent --check             # 检查 secret-tool 与图形会话, 不注册
hx-archguard-agent --mock              # 演示: 不连 polkit 与守护进程, 假密码 dryrun
hx-archguard-agent --theme light       # system | dark | light
```

## 开发与测试

```bash
cmake -S agent -B /tmp/hxag-build -G Ninja && cmake --build /tmp/hxag-build -j8
ctest --test-dir /tmp/hxag-build --output-on-failure     # risk, approvals, controller, procinfo, guard, cards, island
python3 -m pytest -q tests/test_agent_scripts.py         # 安装 / 卸载脚本的切换顺序与回滚
scripts/agent-shots.sh /tmp/hxag-shots                   # Xvfb 截图, 隔离的 HOME 与 XDG 目录
```

`-DHXAG_APP=OFF` 只编核心库和测试 (不需要 polkit-qt6 和 HX-UI-Qt)

截图模式 `--mock --screenshot-dir D` 依次截卡片栈 (polkit 卡片, 密码卡片, 高风险卡片, 主目录卡片) 和管理窗口各页, 亮暗各一遍, 然后退出; `agent-shots.sh` 把 HOME, XDG_CONFIG_HOME 等全部指向临时目录, 会话总线地址指向不存在的套接字, 不碰真实配置
