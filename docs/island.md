# 灵动岛 (HX-Island) 上的待审批卡片

agent 在会话总线上实现 HX-Island 的 `org.hx.Island1.Provider` (契约见 HX-Island `docs/contract.md` 的 D-Bus 一节): 每个待处理的侧边卡片在岛上也有一张 approval 卡片, 岛自动展开, 可以直接点 允许 / 拒绝, 或点「打开」回到 ArchGuard 自己的卡片

## 接口

- 服务名 `org.hx.Island1.Provider.archguard`, 对象 `/org/hx/Island1/Provider`, 接口 `org.hx.Island1.Provider`
- `Cards() -> s`: JSON 数组, 一张侧边卡片一项, 本地 id `c<卡片号>`; 侧边卡片有任何变化时重算, JSON 真的变了才发 `Changed()`
- `Activate(s cardId, s actionId)`: `allow` / `deny` / `open`; 其他动作忽略
- `Answer(s cardId, h text)`: 岛卡片输入框提交的文字 (密码); 岛先把文字写进管道再关掉写端, 只把读端 fd 随调用传过来, agent 非阻塞读最多 4 KiB; 文字不出现在任何总线消息里 (会话总线上的 monitor 只看到一个 fd), 读完清零
- 岛的 `org.hx.Island1.Features() -> as` 含 `input` 时进入输入模式 (下一节); 不含或岛不在时是下表的旧行为
- 代码: `agent/src/core/island_feed.cpp` (卡片与动作, 只依赖 QtCore), `agent/src/sys/island_provider.cpp` (总线与调用方检查), `agent/src/app/agent_app.cpp` (`startIsland`)

| 侧边卡片 | 岛上的卡片 | 岛上的动作 |
|---|---|---|
| polkit, 普通风险, 用自己的密码认证 | 需要授权, urgency 2, 副标题 = 发起者 · 程序 · polkit 的说明, value = 命令行 | 拒绝, 允许, 打开 |
| polkit, 高风险 | 高风险操作需要授权, urgency 3 (每块屏打断) | 拒绝, 去 ArchGuard 授权 (`open`) |
| polkit, 只能用别的身份 (例如 root 密码) | 需要授权 | 拒绝, 去 ArchGuard 授权 (`open`) |
| 密码卡片 (正在等密码) | 同上, 图标 lock | 拒绝, 输入密码 (`open`) |
| 主目录 (enforce 拦下的新建) | 写入主目录根, urgency 2, 副标题 = 卡片上那句话 | 拒绝, 允许一次, 打开 |

### 输入模式 (岛报 `input`)

| 侧边卡片 | 岛上的卡片 | 岛上的动作 |
|---|---|---|
| polkit, 任何风险和身份 | title = polkit 的说明, subtitle = 发起者的名字, 没有时是进程名或发起程序 basename (高风险再加规则名), value = 命令行或 action id, urgency 2 / 高风险 3 | 拒绝, 允许 |
| 密码卡片 (PAM 在等密码, 或 OTP 之类的第二问) | 同上, 图标 lock, 多一个 `input` 对象: `prompt`, `secret` (= 不回显), `error` (上次错了), `identity`, `busy` | 拒绝, 授权 (岛用 `Answer` 送输入框的文字) |
| 主目录 | 同旧行为 | 拒绝, 允许一次, 打开 |

- 岛上的「允许」: `CardModel::act(卡片号, "allow")`, 和侧边卡片的按钮一样; 有保存的密码就直接完成, 没有就同一张卡片变成密码卡片, 仍然停在岛上
- `Answer`: 只对当前是密码卡片且不在验证中的卡片生效, 走 `CardModel::act(卡片号, "submit", {password, remember})`, `remember` 与侧边卡片的开关默认相同 (自己的身份记住, 别的身份从不保存)
- 交接: 停在岛上的卡片变成密码卡片时不再标 keyboard, 浮动卡片不出现; 没停在岛上 (岛 300 ms 内没确认) 或岛走了, 照旧浮动并拿键盘焦点
- 岛上仍没有「总是允许」, 高风险请求仍不会被记住

### 发起者 (`requester`)

每张岛卡片多一个可选对象 `requester`, 就是侧边卡片的 `who` (见 [agent.md](agent.md)「谁在要权限」), 已经清洗过: `name`, `icon` (file:// 图片), `kind` (app / terminal / agent / unit / ssh), `process`, `pid`, `id`, `unverified` + `trustNote`, `chain` (紧凑的一行), `nodes` (每节 `label`, `pid`, `cmd`, `cwd`)。不认识这个字段的岛照样能用: 副标题以发起者的名字开头 (「Claude Code · pacman · …」, 输入模式是名字本身)

### 自动批准的通知

trust.toml 命中并且 PAM 通过后, agent 调岛的 `Push` 发一张 `kind=approval, urgency=1, ttlMs=2500` 的卡片 (标题「已自动允许」, subtitle = 条目标题, value = 程序 basename); urgency 1 的 approval 只在收起的岛上显示几秒, 不展开, 不抢焦点。岛不在时调用安静失败

请求在任何地方结束 (侧边卡片, 托盘, 管理窗口, 超时, polkit 取消) 时侧边卡片被移除, 岛上的卡片随之消失

## 交接: 浮动卡片与岛 (谁显示卡片)

岛在跑时, 卡片先交给岛 (岛的审批卡片自动展开成审批界面, 每块屏顶部都有); ArchGuard 自己的浮动卡片只在岛不在, 没及时确认, 或需要 ArchGuard 自己输入时出现。放置, 堆叠和交接都来自 HX-UI-Qt 的 `NoticeHost` (≥ 0.6.0), ArchGuard 只实现交接的一端 (`sys/island_handoff`) 和把卡片映射成通知的胶水 (`ui/card_notices`)

握手 (不需要改现有契约):

1. 在场: 会话总线上 `org.hx.Island1` 有所有者 (`QDBusServiceWatcher` 跟踪 `NameOwnerChanged`), 且本 provider 已注册。不在场时卡片立刻浮动, 不等
2. 新卡片 → `CardModel` 变化 → `IslandFeed` 重算 → `Changed()` → 岛按契约异步读 `Cards()`
3. 确认: 通过调用方检查的 `Cards()` 读到了这张卡片的本地 id (`c<卡片号>`) = 岛已拿到它, 卡片「停在岛上」(`CardModel` 的 `parked`), 浮动窗口不出现。岛如果在 `org.hx.Island1.Features()` 里列出 `presented` (提议的契约补充, 见下), 改为只认 `Provider.Presented` 报告的「正在显示」
4. 300 ms (`NoticeHost.handoffTimeout`) 内没确认: 浮动卡片出现在当前屏右上角; 之后才到的确认不再收起它 (不让卡片从指针下消失)
5. 岛退出或崩溃 (`org.hx.Island1` 失去所有者): 停在岛上的卡片全部立刻浮动
6. 岛上点「打开」/「去 ArchGuard 授权」/「输入密码」, 托盘或管理窗口要求显示, 或 PAM 开始要密码 (卡片变成 password, 可能在点击之后很久才来): 浮动卡片也显示出来 (岛上的那张保留到请求结束); 只有密码卡片会拿键盘焦点
7. 结束: 无论在岛上还是浮动卡片上回答, 都只走 `CardModel::act` → `Controller::onAction`; 请求结束时卡片被移除, 通知被撤回, 岛在下一次读 `Cards()` 时去掉它。控制器对已结束的请求和正在认证的第二次允许都忽略, `IslandFeed::activate` 对已不存在的卡片返回 Ignored: 两边同时点只生效一次 (`test_island_feed` 的 `bothSurfacesResolveOnce`, `test_card_notices`)

为什么不把浮动卡片贴在岛下面: 岛的位置和大小不在契约里 (岛自己决定 pill / 展开的几何), 贴着它要么复制岛的布局常量, 要么扩契约传几何, 而且两个表面并排显示同一个请求只会让人困惑; 岛展开的审批界面已经在每块屏顶部居中, 浮动卡片在右上角不会与它重叠

`[island] handoff=false` 让卡片始终浮动 (岛上照样有卡片); `[cards] corner=top-right|top-left|bottom-right|bottom-left`

### 提议的契约补充 (HX-Island docs/contract.md, 可选, 向后兼容)

读 `Cards()` 只说明岛拿到了卡片, 不保证正在显示 (例如被别的打断卡片挡着)。提议: 岛的 `org.hx.Island1` 接口加 `Features() -> as` (含 `"presented"`), provider 接口加可选方法 `Presented(s cardIdsJson)`: 岛每次真正显示的本地 id 集合变化时调用。agent 已实现两者 (`IslandProvider::Presented`, 同样做调用方检查; 岛没有 `Features` 时退回「读 Cards() 即确认」)。补丁见交付里的 `island-contract.diff`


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
- 密码只在 ArchGuard 自己的卡片里输入 (原先的做法): 最强理由是密码不离开 agent 进程。否决: 机主要求审批全在岛上完成, 岛就是为了这类交互; 改为管道 fd 传递, 文字不进总线消息, 调用方检查和 KWallet 已有的风险一样
- 密码作为 `Answer` 的字符串参数: 最强理由是最简单。否决: 同一用户的 `dbus-monitor` 能看到会话总线上的消息内容, fd 只暴露一个描述符
