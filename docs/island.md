# 灵动岛 (HX-Island) 上的待审批卡片

agent 在会话总线上实现 HX-Island 的 `org.hx.Island1.Provider` (契约见 HX-Island `docs/contract.md` 的 D-Bus 一节): 每个待处理的侧边卡片在岛上也有一张 approval 卡片, 岛自动展开, 可以直接点 允许 / 拒绝, 或点「打开」回到 ArchGuard 自己的卡片

## 接口

- 服务名 `org.hx.Island1.Provider.archguard`, 对象 `/org/hx/Island1/Provider`, 接口 `org.hx.Island1.Provider`
- `Cards() -> s`: JSON 数组, 一张侧边卡片一项, 本地 id `c<卡片号>`; 侧边卡片有任何变化时重算, JSON 真的变了才发 `Changed()`
- `Activate(s cardId, s actionId)`: `allow` / `deny` / `open`; 其他动作忽略
- 代码: `agent/src/core/island_feed.cpp` (卡片与动作, 只依赖 QtCore), `agent/src/sys/island_provider.cpp` (总线与调用方检查), `agent/src/app/agent_app.cpp` (`startIsland`)

| 侧边卡片 | 岛上的卡片 | 岛上的动作 |
|---|---|---|
| polkit, 普通风险, 用自己的密码认证 | 需要授权, urgency 2, 副标题 = 程序 · polkit 的说明, value = 命令行 | 拒绝, 允许, 打开 |
| polkit, 高风险 | 高风险操作需要授权, urgency 3 (每块屏打断) | 拒绝, 去 ArchGuard 授权 (`open`) |
| polkit, 只能用别的身份 (例如 root 密码) | 需要授权 | 拒绝, 去 ArchGuard 授权 (`open`) |
| 密码卡片 (正在等密码) | 同上, 图标 lock | 拒绝, 输入密码 (`open`) |
| 主目录 (enforce 拦下的新建) | 写入主目录根, urgency 2, 副标题 = 卡片上那句话 | 拒绝, 允许一次, 打开 |

请求在任何地方结束 (侧边卡片, 托盘, 管理窗口, 超时, polkit 取消) 时侧边卡片被移除, 岛上的卡片随之消失

## 安全

- `allow` 只调用 `CardModel::act(卡片号, "allow")` (主目录卡片是 `"once"`), 和侧边卡片上「允许」按钮在 QML 里的调用完全相同, 之后走同一个 `PolkitCards::onCard` → `Controller::onAction`: 风险分级, 身份, 保存的密码, PAM 都不变
- 岛上没有「总是允许」: 岛不能新增授权记忆, 也不能新增「总是允许」的主目录规则
- 能不能 `allow` 按 Activate 那一刻的卡片判断, 不按岛上次读到的: 高风险, 别的身份, 已经在等密码的请求, `allow` 只把 ArchGuard 自己的卡片重新显示出来 (等于 `open`), 绝不批准
- 普通请求没有保存的密码时, `allow` 和点侧边卡片的「允许」一样, 同一张卡片变成 ArchGuard 的密码卡片并显示出来; 密码只在 ArchGuard 的卡片里输入, 从不经过总线或岛
- 不在出卡片时预先查 KWallet 看有没有保存的密码: 那会让钱包在请求一来就弹解锁框, 并且每个请求多读一次密码
- 调用方检查 (`Cards` 和 `Activate` 都查, 命令行只给岛看), 三条都要满足, 否则回 `AccessDenied`, 日志只记原因:
  1. 总线报告的调用方 uid (`GetConnectionUnixUser`) 等于 agent 的 uid
  2. 调用方的唯一名是 `org.hx.Island1` 当前的所有者
  3. 调用方进程 (`GetConnectionUnixProcessID`) 的 `/proc/<pid>/exe` 文件名是 `hx-island` (升级后的 ` (deleted)` 后缀忽略)
- 局限: 2 和 3 只防误用和随手的脚本, 不防同一用户下的恶意程序: 它可以在岛没运行时占用 `org.hx.Island1`, 或者自己启动 hx-island 并注入代码。这不比现状更差: 能以你身份运行代码的程序本来就能在 KWallet 解锁时读出保存的密码 (README「已知限制」), 而岛能批准的范围不超过「有保存的密码时点一下允许」; 高风险请求, 别的身份和授权记忆都碰不到
- 不用 pid 做身份 (pid 可复用), 只在调用那一刻读; uid 来自总线守护进程, 不来自调用方自报

## 开关与开销

- 默认开; `~/.config/hx-archguard/hx-archguard-agent.conf` 里写 `[island]` `enabled=false` 关掉, 重启 agent 生效; 截图模式不开
- 没有定时器: 只在侧边卡片变化时重算 JSON; 岛不在时只多一个总线名
- 名字被占用 (另一个 agent 或 `--mock` 在跑) 时只记一条警告, agent 照常运行

## Alternatives considered

- 什么都不做, 让主人在侧边卡片上点: 最强理由是零新增攻击面。否决: 主人要求在岛上处理, 侧边卡片在全屏应用时也容易错过
- 复用岛现成的 `Push` + `Activated` 信号: 最强理由是不用实现接口。否决: Push 卡片不会随请求在别处结束而消失 (只有到期或被点), 结果靠广播信号 `Activated` 回来, agent 还得自己核对信号来源, 检查并不比现在少
- 系统总线或单独的 Unix socket: 最强理由是 socket 可以用 `SO_PEERCRED` 精确核对。否决: 岛只发现会话总线上的 provider; 会话总线本身只对本用户开放, 同样能拿到 uid 和 pid
- 在岛上直接输入密码: 否决, 密码不经过不受控的通道, 只在 ArchGuard 自己的卡片里输入
