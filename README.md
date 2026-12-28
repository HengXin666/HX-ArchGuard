<p align="center">
  <img src="docs/assets/hero.svg" width="100%" alt="HX-ArchGuard: KDE Plasma 6 上替换 KDE polkit agent 的非模态授权代理与主目录守卫; 右边的贴纸里看板娘坐在关口小桌前举着请求单, 普通的盖章放行, 高风险的红色警示牌搁在一边">
</p>

<p align="center">
  <a href="https://github.com/HengXin666/HX-ArchGuard/actions/workflows/agent.yml"><img alt="agent" src="https://img.shields.io/github/actions/workflow/status/HengXin666/HX-ArchGuard/agent.yml?branch=main&style=flat-square&label=agent&labelColor=0c0b16&color=8b7bff"></a>
  <img alt="agent 0.2.0" src="https://img.shields.io/badge/agent-0.2.0-ffc857?style=flat-square&labelColor=0c0b16">
  <img alt="KDE Plasma 6 Wayland" src="https://img.shields.io/badge/KDE_Plasma_6-Wayland-1D99F3?style=flat-square&logo=kde&logoColor=white">
  <img alt="Qt 6 QML" src="https://img.shields.io/badge/Qt_6-QML-41CD52?style=flat-square&logo=qt&logoColor=white">
  <img alt="Python 3" src="https://img.shields.io/badge/Python-3-3776AB?style=flat-square&logo=python&logoColor=white">
  <img alt="BPF LSM" src="https://img.shields.io/badge/homed-BPF_LSM-58c4ff?style=flat-square&labelColor=0c0b16">
  <img alt="高风险自动批准 0 次" src="https://img.shields.io/badge/高风险自动批准-0_次-8b7bff?style=flat-square&labelColor=0c0b16">
  <a href="LICENSE"><img alt="MIT" src="https://img.shields.io/badge/license-MIT-ffc857?style=flat-square&labelColor=0c0b16"></a>
</p>

<p align="center"><b>系统授权请求不再弹出变暗、挡住全屏的模态对话框</b><br>
侧边卡片 · 托盘 · 灵动岛上点允许 · 密码只输一次 · 高风险每次手点 · 主目录根谁在新建东西都有人看着</p>

<p align="center">
  <img src="docs/assets/terminal.svg" width="100%" alt="终端里 hx-polkit-agent 的真实输出: classify 把装包和 pkexec rm -rf /etc/demo 分成高风险并写出命中的规则, simulate 跑完五个请求 (通知, 密码卡片, 静默批准, 超时, 拒绝), 最后 pytest 135 passed">
</p>

<p align="center"><a href="#快速开始">快速开始</a> · <a href="#它是怎么工作的">工作原理</a> · <a href="#风险规则">风险规则</a> · <a href="#命令行">命令行</a> · <a href="#已知限制">已知限制</a> · <a href="#路线图">路线图</a></p>

---

KDE Plasma 6 (Wayland) 上替换 `polkit-kde-authentication-agent-1` 的授权代理, 外加一个守着主目录根的系统服务:

- 每个 polkit 请求变成一条侧边通知 (允许 / 拒绝 / 总是允许), 常驻在通知中心, 托盘图标里也能找到
- 密码只输入一次, 保存在 Secret Service (KWallet) 里; 之后点一下「允许」即可
- 「总是允许」过的相同请求以后静默批准:
  相同 = 同一 action id + 同一程序 + 同一命令行 (pkexec), 或同一 action id (没有程序的普通动作)
- 高风险请求 (见 `hx_polkit_agent/data/rules.toml`) 每次都必须手动点击, 永远不会被记住或自动批准
- 需要密码时, 屏幕角落弹一张小卡片: 不模态、不变暗、不全局抓键盘
- 终端里的 `sudo` 完全不受影响 (它不走 polkit agent)

仓库里有三样东西:

| 组件 | 是什么 | 详见 |
|---|---|---|
| `agent/` hx-archguard-agent | C++20 / Qt 6 QML 会话代理, 取代 Python 版的界面与 agent | [docs/agent.md](docs/agent.md) |
| `hx_polkit_agent/` hx-polkit-agent | 最早的 Python 版代理, 规则, 记忆授权和密码与新版共用 | 本文「工作方式」以后 |
| `homed/` hx-archguard-homed | root 系统服务 (C + libbpf BPF LSM + sd-bus), 守着主目录根的新建 | [docs/homed.md](docs/homed.md) |

## 它是怎么工作的

<p align="center"><img src="docs/assets/flow.svg" width="100%" alt="HX-ArchGuard 数据流: polkitd, pkexec 与 D-Bus 调用方, hx-archguard-homed 三路请求进 hx-archguard-agent, 按 rules.toml 分级, 查记忆和 trust.toml, 再交给侧边卡片与托盘, HX-Island, 或经 polkit-agent-helper-1 走 PAM 批准"></p>

1. **注册**: agent 直接在系统总线上实现 polkit 文档化的 `org.freedesktop.PolicyKit1.AuthenticationAgent` 接口, 调 `RegisterAuthenticationAgent` 注册到当前图形会话; polkit 不再传程序和命令行, 由 `/proc` 里的 subject / caller pid 补全
2. **分级**: `rules.toml` 把请求分成普通和高风险; 高风险的不查记忆, 不走 trust.toml, 每次都出卡片
3. **记忆与信任**: 普通请求「总是允许」过, 或命中机主写的 `trust.toml` 条目, 又有保存的密码, 就静默批准并记一行日志
4. **出卡片**: 其余的在屏幕角落出侧边卡片 (Wayland 下用 layer-shell, 不抢焦点), 托盘里列出待处理请求; HX-Island 在线时卡片交给岛, 审批在岛上完成
5. **批准**: 允许后用保存的密码交给 `PolkitAgent.Session` + `polkit-agent-helper-1` 走 PAM; 没有密码就弹密码卡片
6. **主目录守卫**: homed 在内核里拦下主目录根名单外的新建 (enforce 时立即 `EACCES`), 事件送到同一个 agent 出卡片, 点允许后加规则, 程序重试即可

## 特性

<p align="center"><img src="docs/assets/features.svg" width="100%" alt="三张特性卡: 不弹模态框 (侧边卡片, 托盘, 灵动岛, 密码只输一次), 高风险永远手点 (rules.toml 命中的不记住不自动批准), 主目录守卫 (BPF LSM 记录并可拦截主目录根的新建)"></p>

<p align="center"><img src="docs/assets/metrics.svg" width="100%" alt="几个数: 135 个 Python 测试不要 polkit 和桌面就能过, 无人处理的请求 5 分钟自动取消, 卡片密码错 3 次放弃本次请求, 60 秒内崩溃 5 次自动退回 KDE agent; 右边贴纸里看板娘拿放大镜看着一座小房子"></p>

## 快速开始

最短的路是 Qt 6 会话代理: 编译, 测试, 确认注册成功后才替换现有 agent, 失败自动回滚

```bash
scripts/agent-install.sh                       # 编译, 测试, 确认注册成功后才替换现有 agent; 失败自动回滚
~/.local/lib/hx-archguard/agent-uninstall.sh   # 恢复 KDE agent (--to-python 回到 Python 版)
scripts/agent-shots.sh                         # 演示数据截图 (Xvfb, 隔离的 HOME)
```

主目录守卫另装, 默认只记录不拦截:

```bash
scripts/homed-install.sh                 # 编译, 安装, 以 audit 启动
hx-archguard events -f                   # 看谁在根目录新建东西
```

Python 版的安装与卸载见下面的 [安装](#安装) 与 [卸载 / 恢复 KDE agent](#卸载--恢复-kde-agent)

## 会话代理 (hx-archguard-agent, Qt 6 QML)

`agent/` 是取代 Python 版界面与 agent 的 C++20 / Qt 6 QML 会话程序, 组件来自 HX-UI-Qt:
polkit 请求和主目录守卫在 enforce 模式下拦下的新建都变成屏幕角落的侧边卡片 (Wayland 下用 layer-shell, 不抢焦点),
托盘列出待处理请求, 管理窗口管理授权记忆, 主目录规则, 最近事件和守卫模式;
规则文件, 记忆授权和保存的密码与 Python 版共用

```bash
scripts/agent-install.sh                       # 编译, 测试, 确认注册成功后才替换现有 agent; 失败自动回滚
~/.local/lib/hx-archguard/agent-uninstall.sh   # 恢复 KDE agent (--to-python 回到 Python 版)
scripts/agent-shots.sh                         # 演示数据截图 (Xvfb, 隔离的 HOME)
```

详见 [docs/agent.md](docs/agent.md)

### 灵动岛 (HX-Island)

agent 默认在会话总线上提供 `org.hx.Island1.Provider.archguard`: 每个待处理请求在 HX-Island 上有一张审批卡片 (岛自动展开, 高风险请求在每块屏打断), 写着做什么, 谁发起, 命令行, 和 拒绝 / 允许。
岛在 `Features()` 里报 `input` 时, 审批全在岛上完成: 任何请求 (高风险, 别的身份) 都能在岛上允许, 等于点侧边卡片的「允许」; 要密码时岛卡片里出一个密码框, 密码经管道 fd 交给 agent, 不进总线消息; 岛接手的卡片 ArchGuard 不再浮出自己的卡片, 岛不在时才浮动。岛上没有「总是允许」。
只接受本用户, 持有 `org.hx.Island1` 且可执行文件是 `hx-island` 的调用方。

<details>
<summary><b>信任自己的工具 (trust.toml)</b>: 机主自己的工具发起的确切命令, 用保存的密码直接批准</summary>

`agent/trust.toml` 列出机主自己的工具发起的请求, 命中时不出卡片: 用已保存的密码直接批准, 岛上闪 2.5 秒「已自动允许」, 日志记一行 `trusted by <条目>` (只有 action, 程序 basename 和命令行哈希)。没有保存的密码时照常出卡片。

每条要同时满足: action, 发起进程 (pkexec 的父进程, D-Bus 调用方) 的规范路径, pkexec 时被执行程序的规范路径和逐个参数 (绝对路径参数必须是你自己的文件且路径上没有符号链接), 发起进程是你的 uid, 会话是本机的活动会话。`org.freedesktop.policykit.exec` 不能只写 action, `org.hx.archguard.*` 不能信任。

默认条目: hx-pxy 客户端给自带的 Mihomo / hx-pxyd 做 `setcap` (两种参数), 以及这个 Mihomo 开 TUN 时的 resolve1 DNS 设置。自己改: `~/.config/hx-polkit-agent/trust.toml` 追加 `[[trust]]`, 或 `disable = ["条目id"]`, 重启 agent 生效; 文件写坏时整个被忽略, 内置条目照常。

关掉: `~/.config/hx-archguard/hx-archguard-agent.conf` 写 `[island]` 和 `enabled=false`。设计与安全取舍见 [docs/island.md](docs/island.md)

</details>

## 主目录守卫 (hx-archguard-homed)

`homed/` 是一个 root 系统服务 (C + libbpf BPF LSM + sd-bus): 记录并可拦截任何程序在主目录根 (例如 `/home/hx`) 新建文件或文件夹,
子目录里的东西不受影响; 默认 audit 模式只记录不拦截; 按「程序 + 名字」配置黑白名单后可切到 enforce;
停止服务即解除全部效果

```bash
scripts/homed-install.sh                 # 编译, 安装, 以 audit 启动
hx-archguard events -f                   # 看谁在根目录新建东西
journalctl -u hx-archguard-homed -f
sudo systemctl stop hx-archguard-homed   # 紧急解除
```

D-Bus 接口, 规则格式, 测试与卸载见 [docs/homed.md](docs/homed.md); 切到 enforce, 回滚和默认白名单见 [docs/homed-enforce.md](docs/homed-enforce.md)

---

下面「工作方式」以后的内容描述 Python 版 hx-polkit-agent

## 工作方式

<details open>
<summary>Python 版的请求流程 (ASCII)</summary>

```
polkitd ──BeginAuthentication──▶ hx-polkit-agent (系统总线 /org/hx/PolkitAgent)
                                   │ risk.py: 按 rules.toml 分级
                                   │ approvals.json: 是否「总是允许」过
                                   ├─ 已记忆 + 普通 + 有保存的密码 → 静默批准
                                   ├─ 否则 → 通知 (允许/拒绝/总是允许) + 托盘
                                   │          └─ 允许 → 用保存的密码; 没有则弹密码卡片
                                   └─ PolkitAgent.Session ─▶ polkit-agent-helper-1 (PAM)
```

</details>

- agent 直接在系统总线上实现 polkit 文档化的 `org.freedesktop.PolicyKit1.AuthenticationAgent`
  接口并调用 `RegisterAuthenticationAgent` 注册到当前图形会话 (`XDG_SESSION_ID`, 否则 logind 的
  `User.Display`)。没有用 Python 子类化 `PolkitAgent.Listener`: PyGObject 对带异步回调的 vfunc 支持
  不稳定; 协议是同一个。PAM 交互仍由 `PolkitAgent.Session` + `polkit-agent-helper-1` 完成。
- 保存的密码错误 (例如改过密码) 时: 自动删除并弹卡片重新输入。卡片连续 3 次密码错误则放弃本次请求。
- 别的身份 (例如只能用 root 密码) 一律走卡片, 不保存那个密码。
- 5 分钟无人处理的请求自动取消。
- 关闭通知不等于拒绝: 请求还在托盘菜单里, 可以「重新显示通知」。
- 日志写到 journal (`journalctl --user -u hx-polkit-agent`), 不含密码、PAM 提示内容或命令行原文
  (只有 action id、程序名和命令行哈希)。

## 风险规则

`hx_polkit_agent/data/rules.toml` 是可读的规则表, 默认高风险的包括:

| 规则 | 内容 |
|---|---|
| pkg-packagekit / pkg-arch | 软件包安装/卸载/升级 (PackageKit, pacman/paru/yay/pamac…) |
| disk-udisks / disk-tools | 格式化、改分区、加密卷、挂载系统盘 (非可移动), gparted/mkfs/cryptsetup… |
| accounts / accounts-tools | 用户/组/密码管理 (accounts-daemon, homed, passwd/usermod…) |
| systemd-unit-files / systemd-tools | 启用/禁用/屏蔽系统服务, pkexec systemctl |
| firmware | fwupd |
| network / bootloader | 系统级网络、DNS、防火墙、主机名; grub/bootctl/efibootmgr/mkinitcpio |
| root-shell-editor | pkexec 运行 shell、解释器、编辑器、文件管理器 |
| root-file-ops / root-perm-ops | pkexec 的 rm/mv/cp/dd/tee… 以及 chmod/chown/setcap… 触及 `$HOME` 之外的路径 (相对路径、`$HOME` 本身、`..`、指向家外的符号链接都算家外) |

自定义: 在 `~/.config/hx-polkit-agent/rules.toml` 里追加 `[[rule]]`, 或写
`disable = ["规则id"]` 停用某条内置规则。用户文件写坏时只会被忽略, 内置规则照常生效。

查看某个请求会被怎么分级:

```bash
hx-polkit-agent classify org.freedesktop.policykit.exec --program /usr/bin/setcap \
    --cmdline "/usr/bin/setcap cap_net_admin+ep /usr/bin/foo"
```

## 安装

依赖 (Arch): `python-gobject` (含 Polkit-1.0 / PolkitAgent-1.0 typelib, 来自 `polkit`)、
`pyside6`、`libsecret` (`secret-tool`)、KWallet 提供的 Secret Service。

```bash
./scripts/install.sh
```

<details>
<summary>安装脚本的顺序, 以及崩溃时怎么退回 KDE agent</summary>

1. `hx-polkit-agent check` 预检依赖; 失败则什么都不改。
2. 复制到 `~/.local/share/hx-polkit-agent`, 安装用户单元 `hx-polkit-agent.service` 和
   `hx-polkit-agent-fallback.service`。
3. 停止 `plasma-polkit-agent.service` → 启动 `hx-polkit-agent.service` (Type=notify, 注册成功才 READY)
   → 10 秒内确认: 服务 active、日志里有 `REGISTERED hx-polkit-agent for session …`、
   `busctl --system` 上该进程导出了 `/org/hx/PolkitAgent`。
4. 确认成功后才 `systemctl --user mask --now plasma-polkit-agent.service` 并 enable 我们的服务;
   任何一步失败都会自动回滚: 停掉我们的、`unmask` 并启动 KDE agent。

运行中反复崩溃 (60 秒内 5 次) 时, `OnFailure=` 会触发 fallback 单元自动 unmask 并启动 KDE agent,
并发一条通知; 修好后重新运行 `install.sh`。

</details>

## 卸载 / 恢复 KDE agent

```bash
~/.local/share/hx-polkit-agent/scripts/uninstall.sh          # 保留记忆授权与保存的密码
~/.local/share/hx-polkit-agent/scripts/uninstall.sh --purge  # 一并删除
```

手动恢复 (任何情况下都可用):

```bash
systemctl --user disable --now hx-polkit-agent.service
systemctl --user unmask plasma-polkit-agent.service
systemctl --user start plasma-polkit-agent.service
```

## 命令行

```bash
hx-polkit-agent approvals list            # 列出记忆的授权 (不含命令行原文, 只有哈希)
hx-polkit-agent approvals revoke <id>
hx-polkit-agent approvals clear
hx-polkit-agent forget-password           # 删除保存在 KWallet 里的密码
hx-polkit-agent run --dry-run             # 不连 polkit, 用假请求演示通知/托盘/卡片 (假密码: dryrun)
hx-polkit-agent simulate examples/simulate.json   # 无界面按脚本模拟, 打印每一步决定
hx-polkit-agent check
```

记忆授权文件: `~/.config/hx-polkit-agent/approvals.json` (权限 0600; dry-run 用 `approvals.dryrun.json`)。

## 已知限制

- **Wayland 下没有 layer-shell-qt 时卡片位置由合成器决定**: 普通 Wayland 窗口不能自己定位, 「当前屏右上角」
  只在有 layer-shell (KWin, wlroots 系) 或 X11 时生效。卡片仍然是小窗口、不模态、不变暗。
- 通知按钮的样式由 Plasma 决定; 「总是允许」在高风险请求上不出现。
- 静默批准仍要经过 PAM: 需要已保存的密码; 如果 PAM 配置了指纹等其他方式, 会退回卡片。
- 保存密码意味着: 能以你身份运行代码的程序, 在 KWallet 解锁时也能读到它。这是「只输入一次」的代价。
- trust.toml 防不了以你身份运行的恶意程序: 它可以伪造 `/tmp/.mount_HX-Pxy*` 下的发起程序, 或替换 `~/.local/share/hx-pxy-client/bin` 里的二进制再请求 setcap。能做到这些的程序本来就能读出保存的密码, 条目只把范围限定在那几条确切的命令上。

## 项目进展

<p align="center"><img src="https://raw.githubusercontent.com/HengXin666/HX-ArchGuard/readme-stats/stats.svg" width="100%" alt="HX-ArchGuard 进展卡: 提交数, 合入的 PR, 净增代码行, 活跃天数, 净代码行折线与每日提交柱"></p>

<sub>由 `.github/workflows/readme-stats.yml` 在每次合入和每周一从 git 历史重画, 发到孤儿分支 `readme-stats`, 不往 main 加提交</sub>

## 路线图

- [x] hx-polkit-agent 0.1.0: 非模态 polkit 授权代理, 从 `/proc` 补全发起程序
- [x] 主目录根新建守卫 (BPF LSM + sd-bus 守护进程), 默认只记录 (#2)
- [x] Qt 6 QML 会话代理首次编译, polkit 取消按 cookie 结束对应请求 (#3)
- [x] homed enforce 上线: 收紧授权, 默认白名单, 无代理时退回 audit (#4)
- [x] 待审批请求上灵动岛 (#6), 审批卡改用 NoticeHost 并跟随活动屏 (#8)
- [x] CI 在 Arch 容器编译 agent, 机主只安装 (#10); 安装时重启旧 agent, 失败回到上一版 (#12)
- [x] 审批全在岛上完成, 自己的工具按 trust.toml 自动批准 (#14)
- [x] 审批卡片说清是谁在要权限: 应用名, 进程名与进程链 (#16)
- [ ] 主目录根写入审批的总需求 #1 仍开着, 后续跟进在那里; 别的还没有排期, 欢迎开 issue

## 开发

```bash
python3 -m pytest -q
```

测试不需要 polkit 或桌面: GI 用 `tests/fake_gi.py` 代替, 安装脚本用假的 systemctl/journalctl/busctl 跑,
Qt 部分在 `QT_QPA_PLATFORM=offscreen` 下测试 (没装 PySide6 时跳过)。

会话代理用 CMake 构建, 测试是 `ctest` (QtTest) 与 `tests/test_agent_scripts.py`:

```bash
cmake -S agent -B build -G Ninja && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

| 目录 | 内容 |
|---|---|
| `agent` | C++20 / Qt 6 QML 会话代理: `src/core` 只依赖 QtCore, 界面只用 HX-UI-Qt, 内置 `trust.toml` |
| `hx_polkit_agent` | Python 版代理, 规则表 `data/rules.toml`, CLI |
| `homed` | 主目录守卫: BPF LSM 程序, root 守护进程, `hx-archguard` 命令行 |
| `scripts` | 安装, 卸载, 截图, homed 自检与端到端测试 |
| `examples` | `simulate.json`: 无界面模拟的请求脚本 |
| `tests` | pytest 用例与 `fake_gi.py` |
| `docs` | [agent.md](docs/agent.md), [island.md](docs/island.md), [homed.md](docs/homed.md), [homed-enforce.md](docs/homed-enforce.md), [homed-audit-summary.md](docs/homed-audit-summary.md) |

## 参与贡献

- 先开 issue 说清要解决什么, 一个 PR 对应一个 issue, 分支从 `main` 开
- 守住 [AGENTS.md](AGENTS.md): 日志里不出现密码, PAM 提示内容或 pkexec 命令行原文; 高风险请求永远不能被记忆; 安装脚本确认新 agent 注册成功前不 mask KDE agent
- 改 controller, risk, approvals 前后跑 `python3 -m pytest -q`; 改 `agent/` 跑 `ctest`; 截图只用 `scripts/agent-shots.sh` 或 `--mock` 加隔离的 HOME
- PR 正文写 `## Why` 与 `Closes #N`, CI (agent) 绿后 squash 合入
- README 的卡片 (`docs/assets/*.svg`) 由 `docs/assets/showcase.json` 生成, 不手改 SVG: 改 json 后按 HX-Home skill `hx-readme-showcase` 跑 `showcase.py` 再生成

## 许可

[MIT](LICENSE) © 2026 Heng_Xin

---

<p align="center">
  <img src="docs/assets/art/sticker.png" width="96" alt="看板娘拿着放大镜, 弯腰查看一座小房子的门口">
  <br><sub>看板娘守在主目录门口, 谁想在根目录新建东西, 她都要先看一眼</sub>
</p>
