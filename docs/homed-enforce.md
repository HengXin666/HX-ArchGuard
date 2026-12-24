# 主目录守卫: 切到 enforce 与回滚

enforce 下, 主目录根里名单外的新建直接返回 `EACCES`, 同时在会话代理 (hx-archguard-agent) 里弹一张卡片. 本文是切换前的准备, 切换, 回滚, 以及没有代理时怎么办

## 拦截怎么送到代理

```
程序 mkdir ~/.foo ─▶ BPF LSM: 名单外 ─▶ 立即 EACCES (内核里不能等人点按钮)
                         │ ringbuf
                         ▼
hx-archguard-homed ── Event(verdict=denied) ──▶ 会话代理 ── AckEvent(id) ──▶ homed
                                                  │ 卡片: 允许一次 / 总是允许 / 拒绝 / 总是拒绝
                                                  └─ AddRule (polkit, 管理员认证, 保留 5 分钟) ─▶ 程序重试时放行
```

BPF LSM 钩子跑在系统调用里, 不能睡眠等用户态回答, 所以这次调用一定先失败; 卡片加的规则让程序下一次重试成功. 「允许一次」的临时规则 2 分钟后或重试成功后删掉

## 没有代理应答时: 退回 audit

守护进程只在满足下面两条时把 enforce 写进内核, 否则实际按 audit 只记录 (`homed.conf` 里仍是 enforce):

- 至少有一个会话代理调用过 `RegisterAgent` 且还连在总线上 (只接受目标目录属主或 root)
- 最近的 denied 事件都在 `agent_timeout` 秒 (默认 10) 内收到了 `AckEvent`

代理重新登记, 或迟到的应答到了, 就回到 enforce. `hx-archguard mode` 显示实际状态, 例如 `enforce (effective audit: no session agent)`; journal 里有 `effective mode enforce -> audit: ...`

默认选 audit (失效时放行) 的理由:

- 代理崩溃, 卡死, 没升级或还没登录时, 被拦的程序只会看到 `EACCES`, 用户既看不到也批不了, 桌面上的东西会莫名坏掉; 放行并记下 `would-deny` 不会弄坏任何东西, 事后还能查
- 与现有的失效方向一致: BPF 加载失败, 守护进程停止或崩溃时都是不拦
- 代价: 同一用户下能杀掉代理进程的程序, 也能借此让守卫只记录. 要失效时照样拦截, 在 `homed.conf` 写 `no_agent = enforce`

没有桌面的会话 (SSH, TTY) 可以用 `hx-archguard watch` 当代理: 打印并应答 denied 事件, 规则用 `hx-archguard allow` 手动加

## 切换前

1. 守护进程, 命令行, polkit 策略和会话代理都换成本版本. 旧代理不会登记, 新守护进程会一直退回 audit; 旧守护进程没有退回机制
2. audit 至少跑几天, 期间正常使用 (开关 Steam, 改主题, `git config --global` 等)
3. 导入默认白名单 `data/homed-whitelist.json`, 再看还有哪些写入没被盖住; 汇总见 [homed-audit-summary.md](homed-audit-summary.md)

## 切换步骤 (机主执行)

```bash
cd ~/Loli/code/HXLoLis/infra/HX-ArchGuard

# 1. 安装新版守护进程, 命令行与 polkit 策略 (auth_admin_keep); 已在运行的服务要手动重启
scripts/homed-install.sh
sudo systemctl restart hx-archguard-homed
hx-archguard mode                        # audit

# 2. 会话代理 (用户级, 已装过也要重装, 新版本才会登记)
scripts/agent-install.sh
journalctl -u hx-archguard-homed -n 20 | grep 'session agent'   # registered (uid 1000)

# 3. 默认白名单 (root 调用不经 polkit; 程序不存在的条目跳过)
scripts/homed_rules.py import data/homed-whitelist.json --dry-run
sudo scripts/homed_rules.py import data/homed-whitelist.json
hx-archguard rules

# 4. 还有遗漏吗 (读守护进程最近 2000 条); 有就逐条确认后 sudo hx-archguard allow ...
scripts/homed_rules.py suggest --known data/homed-whitelist.json

# 5. 切换并写回 homed.conf
sudo hx-archguard mode enforce --persist
hx-archguard mode                        # enforce; 若显示 effective audit, 说明代理没登记

# 6. 试一次: 失败 (Permission denied) 并弹卡片, 点「拒绝」
mkdir ~/zz-enforce-test
```

## 回滚

```bash
sudo hx-archguard mode audit --persist       # 一条命令: 立即退回 audit 并写回 homed.conf, 重启后也保持
sudo systemctl stop hx-archguard-homed       # 紧急: 立即没有任何效果 (重启后按 homed.conf 回来)
scripts/homed-uninstall.sh                   # 整个卸掉, 保留配置和规则
```

`mode audit --persist` 在守护进程没在跑时也会改写 `homed.conf`; 改写失败 (没用 sudo) 时报错退出, 运行中的模式已经是 audit

## 验证

```bash
make -C homed test                 # 规则, 配置, 退回逻辑的单元测试
scripts/homed-e2e.sh               # 无 BPF, 私有总线: 守护进程 + 命令行代理 + Qt 代理后端
scripts/homed-selftest.sh          # sudo 与 BPF LSM: 真实拦截, 无代理退回, 不应答超时, 回滚
```
