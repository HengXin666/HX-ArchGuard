# 主目录守卫 audit 记录汇总

数据: 机主机器上 `hx-archguard events -n 2000`, 2026-12-24 23:52 到 2026-12-25 01:32 (CST), 约 1.7 小时, 共 119 条, 全是 `would-deny` (audit, 0 条规则)

```bash
scripts/homed_rules.py summary events.txt          # 下表
scripts/homed_rules.py suggest events.txt --known data/homed-whitelist.json   # 白名单没盖住的组
```

| 次数 | 程序 | 名字模式 | 操作 | 结果 |
|---:|---|---|---|---|
| 118 | `/usr/bin/zsh` | `.zhistory.*` (全是 `.zhistory.LOCK`) | symlink | would-deny |
| 1 | `/usr/bin/mknod` | `zz-hx-archguard-probe` | mknod | 安装脚本的探针, 汇总时跳过 |

`suggest --known data/homed-whitelist.json` 对这批记录输出 0 条: 默认白名单已覆盖全部

## 窗口里没出现, 但白名单照样放行的写入

这段时间太短, 没碰到 Steam 启动, `git config --global`, 改 KDE 主题之类的操作. 下面这些按程序的已知行为加进 `data/homed-whitelist.json`; 除 less 和 xauth 外, 主目录根里都有对应的文件, 说明这些程序在这台机器上写过

| 名字模式 | 程序 | 依据 |
|---|---|---|
| `.zsh_history.*`, `.zcompdump*` | zsh | 历史文件的锁和重写 (`.LOCK`, `.new`), compinit / zcompile 生成的 dump |
| `.bash_history-*` | bash | bash 5 先写 `HISTFILE-<pid>.tmp` 再改名 |
| `.gitconfig.lock`, `.git-credentials.lock` | git | 写全局配置和凭据前先建锁文件再改名 |
| `.gtkrc-2.0*` | 任何程序 | KDE 的 kde-gtk-config 经临时名保存; 写入进程随 Plasma 版本变化 |
| `.claude.json*` | 任何程序 | Claude Code 经 `.claude.json.tmp.<pid>.<时间>` 保存并留 `.backup`; 程序在主目录下按版本分目录 |
| `.steampid`, `.steampath` | 任何程序 | Steam 每次启动重建这两个符号链接; 客户端在主目录下 |
| `.viminf*`, `.lesshst*`, `.Xauthority*` | vim, less, xauth | 先写临时名 (`.viminfz.tmp`, `.lesshst.tmp`, `-c` / `-l` 锁) 再改名 |

程序在主目录下或路径会变的写为 `*`: 规则按 inode 认程序, 路径不固定就认不住; 代价是任何程序都能建这些名字

## 切 enforce 前

至少再跑几天 audit (包含开关 Steam, 改主题, 改 git 配置), 然后:

```bash
scripts/homed_rules.py suggest --known data/homed-whitelist.json > /tmp/extra.json   # 读守护进程的最近 2000 条
```

`extra.json` 应该为空, 或只有确认过的条目; 见 `docs/homed.md`「切到 enforce」
