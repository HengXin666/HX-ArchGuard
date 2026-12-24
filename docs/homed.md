# 主目录守卫 hx-archguard-homed

目标: 不让任何程序在主目录根 (例如 `/home/hx`) 私自新建文件或文件夹, 比如自建的缓存目录.
只管根目录这一层; 放进已有子目录里的东西不受影响.

- 每一次「在根目录新建条目」的尝试都会被记录: 谁 (程序路径, comm, pid, uid), 做什么, 叫什么名字.
- 按程序和名字配置黑白名单, 之后可以切到拦截 (enforce) 模式, 名单外的新建直接返回 `EACCES`.
- 默认是 audit 模式: 只记录, 从不拦截.
- enforce 只在有会话代理登记并及时应答时才真正拦截, 否则退回只记录; 切换, 回滚和默认白名单见 [homed-enforce.md](homed-enforce.md).

## 工作方式

```
内核 BPF LSM (homed.bpf.c)
  path_mkdir / path_mknod / path_symlink / path_link / path_rename
    父目录不是目标目录 (dev + inode 不匹配) → 立即放行, 什么都不做
    是目标目录 → 查规则 map → 判定 → ringbuf 事件 → (enforce 且不允许) 返回 -EACCES
          │
hx-archguard-homed (root, systemd 系统服务)
  加载/挂载 BPF, 同步规则 map, 读事件 → journal + 最近事件表 + D-Bus 信号
  D-Bus: org.hx.ArchGuard1 /org/hx/ArchGuard1 org.hx.ArchGuard1.Home
          │
hx-archguard (命令行) / 之后的侧边卡片界面
```

拦截的操作:

| op | 内核钩子 | 例子 |
|---|---|---|
| mkdir | path_mkdir | `mkdir ~/.foo` |
| create | path_mknod (普通文件) | `touch ~/x`, `open(O_CREAT)`, `echo > ~/x` |
| mknod | path_mknod (其他类型) | `mkfifo ~/p`, unix socket bind |
| symlink | path_symlink | `ln -s a ~/b` |
| link | path_link | `ln a ~/b`, O_TMPFILE + linkat |
| rename | path_rename, 目标名不存在时 | `mv ~/sub/a ~/b`, `mv ~/a ~/b` |

不拦截: 改名覆盖已有条目 (原子保存 `x.tmp → x` 中的那一步), 读写已有文件, 删除, 子目录里的一切.
注意原子保存的第一步 (新建 `x.tmp`) 本身是新建, 会被记录; 定白名单时要把这类临时名算进去.

## 判定

规则 = (程序, 名字模式, allow|deny).

- 程序: 绝对路径 (按文件的 dev + inode 匹配) 或 `*` (任何程序).
  脚本的「程序」是解释器 (`/usr/bin/python3` 等), 同一解释器跑的脚本无法区分.
- 名字模式: `*` 任意名字; `前缀*` (前缀最多 32 字节); 或精确名字 (少于 64 字节, 不含 `/`).
- 有 deny 命中 → 拒绝; 否则有 allow 命中 → 允许; 否则 → 拒绝 (名单外).
- audit 模式下「拒绝」只记为 `would-deny`, 不拦截; enforce 模式下记为 `denied` 并返回 `EACCES`.
- 程序升级后 inode 会变: 守护进程每 15 秒重新 stat 规则里的程序, 新 inode 自动加入 (旧的也保留, 还在跑的旧进程照样匹配).

事件里的 verdict: `allowed` (allow 规则命中), `would-deny` (audit 下会被拒), `denied` (enforce 下已拒).

## 配置与文件

| 路径 | 作用 |
|---|---|
| `/etc/hx-archguard/homed.conf` | 配置: `user` (守护谁的主目录, 主目录取自 passwd) 或 `home`, `mode` (off / audit / enforce, 默认 audit), 可选 `rules`, `agent_timeout` (秒, 默认 10), `no_agent` (audit / enforce, 默认 audit) |
| `/var/lib/hx-archguard/rules.json` | 规则, 由守护进程写入 (先写临时文件再改名) |
| `/usr/lib/hx-archguard/hx-archguard-homed` | 守护进程 (BPF 对象编译进二进制) |
| `/usr/local/bin/hx-archguard` | 命令行 |
| `/etc/systemd/system/hx-archguard-homed.service` | 系统单元 |
| `/etc/dbus-1/system.d/org.hx.ArchGuard1.conf` | D-Bus 总线名策略 |
| `/usr/share/polkit-1/actions/org.hx.archguard.policy` | polkit 动作 `org.hx.archguard.manage` |

`SetMode` 只改运行中的模式, 不写回配置: 重启服务或重启电脑后回到 `homed.conf` 里的模式.
要长期生效用 `sudo hx-archguard mode <模式> --persist`: 先 `SetMode`, 再改写 `homed.conf` 的 `mode` 行.

`rules.json` 也可以手改, 改完 `systemctl reload hx-archguard-homed` (SIGHUP); 文件写坏时保留当前规则并在 journal 里报错.

## D-Bus 接口

总线: system; 名字 `org.hx.ArchGuard1`; 对象 `/org/hx/ArchGuard1`; 接口 `org.hx.ArchGuard1.Home`.

| 成员 | 签名 | 权限 |
|---|---|---|
| `GetMode() -> s` | `off` / `audit` / `enforce` | 任何人 |
| `GetTarget() -> s` | 被守护的目录 | 任何人 |
| `SetMode(s mode)` | | polkit |
| `ListRules() -> a(ssss)` | (id, exe, pattern, decision) | 任何人 |
| `AddRule(s exe, s pattern, s decision) -> s id` | 同一 exe + pattern 已有时更新 decision 并返回原 id | polkit |
| `RemoveRule(s id)` | | polkit |
| `RecentEvents(u limit) -> a(tssuussst)` | 最近 limit 条 (内存里最多 2000), 旧的在前; 元素同 Event 信号的参数 | 任何人 |
| `GetEffectiveMode() -> (s mode, s reason)` | 实际写进 BPF 的模式; 与 GetMode 不同时 reason 说明原因 (`no session agent` / `session agent did not answer`) | 任何人 |
| `RegisterAgent()` | 登记为会话代理; 断开总线即注销 | 目标目录的属主或 root |
| `AckEvent(t id)` | 会话代理收到 denied 事件的应答 | 已登记的会话代理 |
| 信号 `Event(t id, s op, s name, u pid, u uid, s exe, s comm, s verdict, t time_usec)` | 每次尝试一条; time_usec 是 Unix 微秒 | |

- 改动类方法走 polkit 动作 `org.hx.archguard.manage`: 一律要管理员认证, 活动会话里认证一次保留 5 分钟 (allow_active=auth_admin_keep); root 调用不经 polkit.
  被拦的程序和用户同一会话, 若活动会话直接允许, 它就能自己 `hx-archguard allow` 或 `mode audit` 绕过守卫.
  会话代理把这个动作按高风险处理 (`rules.toml` 的 `archguard-homed`): 每次都要手动点允许, 不能「总是允许」, 不会静默批准.
- `exe` 优先取 `/proc/<pid>/exe` (inode 必须一致), 进程已退出时按 inode 在缓存和 `/usr/bin` 等目录里找; 找不到时是 `?<文件名>`.
- 名字里的非 UTF-8 字节和控制字符显示为 `?`.

## 命令行

```bash
hx-archguard mode                  # 当前模式; enforce 被退回时显示 enforce (effective audit: 原因)
sudo hx-archguard mode audit       # 切模式 (运行期)
sudo hx-archguard mode audit --persist   # 切模式并写回 homed.conf
hx-archguard target
hx-archguard rules
hx-archguard allow /usr/bin/foo '.foo*'
hx-archguard allow '*' Downloads
hx-archguard deny /usr/bin/bar '*'
hx-archguard rm <id>
hx-archguard events -n 100         # 最近事件
hx-archguard events -f             # 持续跟随
hx-archguard watch                 # 没有桌面时充当会话代理: 打印并应答 denied 事件
journalctl -u hx-archguard-homed -f
```

## 安全性

- BPF 程序只在守护进程活着时挂载 (不 pin): `systemctl stop hx-archguard-homed` 或进程崩溃 = 立即没有任何效果.
- BPF 加载或挂载失败时守护进程直接退出, 什么都不拦; 连续失败 3 次后 systemd 不再重启它.
- 不在目标目录里的操作在内核里第一步就返回, 不查规则, 不发事件.
- 紧急恢复 (任何情况下):

```bash
sudo systemctl stop hx-archguard-homed       # 立即解除
sudo hx-archguard mode audit --persist       # 或者退回 audit, 重启后也保持
```

## 安装

依赖 (Arch): `clang`, `libbpf`, `systemd-libs`; 内核需要 `CONFIG_BPF_LSM=y`, `CONFIG_SECURITY_PATH=y`, 并且 `lsm=` 里有 `bpf`
(`cat /sys/kernel/security/lsm`).

```bash
scripts/homed-install.sh          # 编译到 /tmp/hx-archguard-homed-build, 安装并以 audit 启动
```

- 第一次安装时按当前用户生成 `/etc/hx-archguard/homed.conf` (mode = audit); 已存在就保留.
- 配置是 enforce 时安装脚本拒绝启动, 除非显式 `HG_ALLOW_ENFORCE=1`.
- 服务没起来 (或 D-Bus 不通) 时自动 `disable --now` 回滚.

## 卸载

```bash
scripts/homed-uninstall.sh            # 停止并删除程序, 单元, D-Bus 与 polkit 文件; 保留配置与规则
scripts/homed-uninstall.sh --purge    # 一并删除 /etc/hx-archguard 和 /var/lib/hx-archguard
```

手动卸载等价于:

```bash
sudo systemctl disable --now hx-archguard-homed
sudo rm -f /etc/systemd/system/hx-archguard-homed.service /usr/lib/hx-archguard/hx-archguard-homed \
    /usr/local/bin/hx-archguard /etc/dbus-1/system.d/org.hx.ArchGuard1.conf \
    /usr/share/polkit-1/actions/org.hx.archguard.policy
sudo systemctl daemon-reload
```

## 开发与测试

```bash
make -C homed test                 # 规则匹配, 规则文件, JSON, 配置解析的单元测试; 不需要 root
make -C homed                      # 产物在 /tmp/hx-archguard-homed-build (O=... 可改)
make -C homed format               # clang-format
scripts/homed-e2e.sh               # 守护进程与会话代理的 D-Bus 约定, BPF 换成 fifo, 私有总线, 不需要 root
scripts/homed-selftest.sh          # 集成测试, 需要 sudo 和 BPF LSM
```

`homed-selftest.sh` 只用 `/tmp/hx-archguard-selftest.*` 下的临时目标目录和一条私有 D-Bus 总线 (不碰系统总线, 不碰真实主目录):
audit 只记录不拦截; enforce 没有会话代理时只记录, 有 `hx-archguard watch` 登记后拦截 mkdir / touch / 重定向 / mkfifo / ln -s / ln / 改名成新名字, 放行改名覆盖, 追加写, 子目录内新建, 目标目录外的操作;
allow / deny 规则即时生效且写入规则文件; 不应答的代理超时后退回 audit; `mode audit --persist` 写回配置; 停止守护进程后一切恢复.

BPF 侧不需要 bpftool: `bpf/vmlinux_min.h` 只声明用到的几个内核结构体字段, 由 libbpf 按内核 BTF 做 CO-RE 重定位.
