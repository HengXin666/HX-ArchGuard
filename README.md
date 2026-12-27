<p align="center"><img src="docs/img/avatar.png" width="200" alt="HX ArchGuard 看板娘"></p>

# hx-polkit-agent

KDE Plasma 6 (Wayland) 上替换 `polkit-kde-authentication-agent-1` 的授权代理。
目标: **系统授权请求不再弹出变暗、挡住全屏的模态对话框**。

- 每个 polkit 请求变成一条侧边通知 (允许 / 拒绝 / 总是允许), 常驻在通知中心, 托盘图标里也能找到。
- 密码只输入一次, 保存在 Secret Service (KWallet) 里; 之后点一下「允许」即可。
- 「总是允许」过的相同请求以后静默批准:
  相同 = 同一 action id + 同一程序 + 同一命令行 (pkexec), 或同一 action id (没有程序的普通动作)。
- 高风险请求 (见 `hx_polkit_agent/data/rules.toml`) 每次都必须手动点击, 永远不会被记住或自动批准。
- 需要密码时, 屏幕角落弹一张小卡片: 不模态、不变暗、不全局抓键盘。
- 终端里的 `sudo` 完全不受影响 (它不走 polkit agent)。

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

agent 默认在会话总线上提供 `org.hx.Island1.Provider.archguard`: 每个待处理请求在 HX-Island 上也有一张审批卡片 (岛自动展开, 高风险请求在每块屏打断), 点 允许 / 拒绝 等于点侧边卡片上的同名按钮, 走同一条代码路径。
高风险请求, 只能用别的身份认证的请求和正在等密码的请求, 岛上只有「拒绝」和回到 ArchGuard 卡片的按钮, 岛永远不能批准它们, 也没有「总是允许」; 密码只在 ArchGuard 自己的卡片里输入。
只接受本用户, 持有 `org.hx.Island1` 且可执行文件是 `hx-island` 的调用方。
关掉: `~/.config/hx-archguard/hx-archguard-agent.conf` 写 `[island]` 和 `enabled=false`。设计与安全取舍见 [docs/island.md](docs/island.md)

下面「工作方式」以后的内容描述 Python 版 hx-polkit-agent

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

## 工作方式

```
polkitd ──BeginAuthentication──▶ hx-polkit-agent (系统总线 /org/hx/PolkitAgent)
                                   │ risk.py: 按 rules.toml 分级
                                   │ approvals.json: 是否「总是允许」过
                                   ├─ 已记忆 + 普通 + 有保存的密码 → 静默批准
                                   ├─ 否则 → 通知 (允许/拒绝/总是允许) + 托盘
                                   │          └─ 允许 → 用保存的密码; 没有则弹密码卡片
                                   └─ PolkitAgent.Session ─▶ polkit-agent-helper-1 (PAM)
```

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

安装脚本的顺序:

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

## 开发

```bash
python3 -m pytest -q
```

测试不需要 polkit 或桌面: GI 用 `tests/fake_gi.py` 代替, 安装脚本用假的 systemctl/journalctl/busctl 跑,
Qt 部分在 `QT_QPA_PLATFORM=offscreen` 下测试 (没装 PySide6 时跳过)。

许可证: MIT
