#!/usr/bin/env bash
# 安装 hx-polkit-agent 并替换 KDE 的 polkit agent。
#
# 顺序 (一个会话只能有一个 agent):
#   1. 预检依赖 (不动任何服务)
#   2. 复制文件到 ~/.local/share/hx-polkit-agent, 安装用户单元
#   3. 停 KDE agent -> 启动我们的 -> 10 秒内确认注册成功
#   4. 成功才 mask KDE agent 并 enable 我们的; 失败自动回滚 (unmask + 启动 KDE agent)
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="${HX_POLKIT_DEST:-$HOME/.local/share/hx-polkit-agent}"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}"
UNIT_DIR="$CONF/systemd/user"
KDE=plasma-polkit-agent.service
OURS=hx-polkit-agent.service
FALLBACK=hx-polkit-agent-fallback.service
READY_LINE="REGISTERED hx-polkit-agent for session"
VERIFY_TIMEOUT="${HX_VERIFY_TIMEOUT:-10}"
KDE_AUTOSTART=polkit-kde-authentication-agent-1.desktop

say() { printf '\033[1m[hx-polkit-agent]\033[0m %s\n' "$*"; }
uctl() { systemctl --user "$@"; }

# ---------- 1. 预检 ----------
if [[ "${HX_SKIP_PREFLIGHT:-0}" != 1 ]]; then
    say "检查依赖…"
    python3 "$SRC/bin/hx-polkit-agent" check || { say "依赖不全, 未做任何改动"; exit 1; }
fi

# ---------- 2. 文件与单元 ----------
say "复制到 $DEST"
mkdir -p "$(dirname "$DEST")"
rm -rf "$DEST.new"
mkdir -p "$DEST.new"
cp -r "$SRC/hx_polkit_agent" "$SRC/bin" "$SRC/README.md" "$SRC/LICENSE" "$DEST.new/"
cp -r "$SRC/scripts" "$DEST.new/"
cp -r "$SRC/systemd" "$SRC/data" "$DEST.new/"
find "$DEST.new" -name __pycache__ -type d -prune -exec rm -rf {} +
if [[ -d "$DEST" ]]; then rm -rf "$DEST.bak"; mv "$DEST" "$DEST.bak"; fi
mv "$DEST.new" "$DEST"
chmod +x "$DEST/bin/hx-polkit-agent"

# 让 Plasma 通知能找到应用名/图标 (通知里的 desktop-entry hint)
mkdir -p "$HOME/.local/share/applications"
install -m644 "$SRC/data/hx-polkit-agent.desktop" "$HOME/.local/share/applications/"

mkdir -p "$UNIT_DIR"
install -m644 "$SRC/systemd/$OURS" "$SRC/systemd/$FALLBACK" "$UNIT_DIR/"
uctl daemon-reload

# ---------- 3. 切换 ----------
kde_was_active=0
if uctl is-active --quiet "$KDE"; then kde_was_active=1; fi
since="$(date '+%Y-%m-%d %H:%M:%S')"

rollback() {
    trap - ERR INT TERM
    say "注册失败, 回滚到 KDE agent…"
    uctl stop "$OURS" 2>/dev/null || true
    uctl disable "$OURS" 2>/dev/null || true
    uctl unmask "$KDE" 2>/dev/null || true
    uctl start "$KDE" || say "警告: KDE agent 启动失败, 请手动: systemctl --user start $KDE"
    say "最近日志:"
    journalctl --user -u "$OURS" --since "$since" --no-pager -n 30 -o cat 2>/dev/null || true
    exit 1
}

registered() {
    uctl is-active --quiet "$OURS" || return 1
    journalctl --user -u "$OURS" --since "$since" --no-pager -o cat 2>/dev/null \
        | grep -qF "$READY_LINE" || return 1
    # 额外用 busctl 确认 agent 对象已导出在系统总线上
    if command -v busctl >/dev/null; then
        local pid name
        pid="$(uctl show -p MainPID --value "$OURS")"
        name="$(busctl --system list --no-legend 2>/dev/null | awk -v p="$pid" '$1 ~ /^:/ && $2 == p {print $1; exit}')"
        [[ -n "$name" ]] || return 1
        busctl --system introspect "$name" /org/hx/PolkitAgent 2>/dev/null \
            | grep -q org.freedesktop.PolicyKit1.AuthenticationAgent || return 1
    fi
}

trap rollback ERR INT TERM
say "停止 KDE agent ($KDE)"
uctl stop "$KDE" || true
say "启动 $OURS"
timeout $((VERIFY_TIMEOUT + 5)) systemctl --user start "$OURS" || rollback

ok=0
for _ in $(seq 1 "$((VERIFY_TIMEOUT * 2))"); do
    if registered; then ok=1; break; fi
    sleep 0.5
done
[[ $ok == 1 ]] || rollback
trap - ERR INT TERM

# ---------- 4. 固化 ----------
say "注册成功, 屏蔽 KDE agent 并开机自启"
uctl mask --now "$KDE"
uctl enable "$OURS"
if [[ -f "/etc/xdg/autostart/$KDE_AUTOSTART" && ! -e "$CONF/autostart/$KDE_AUTOSTART" ]]; then
    mkdir -p "$CONF/autostart"
    printf '[Desktop Entry]\nType=Application\nName=polkit-kde-agent (由 hx-polkit-agent 停用)\nHidden=true\nX-HX-Polkit-Agent=1\n' \
        > "$CONF/autostart/$KDE_AUTOSTART"
fi
[[ $kde_was_active == 1 ]] || say "提示: 安装前 KDE agent 本来就没有运行"
say "完成。管理记忆授权: $DEST/bin/hx-polkit-agent approvals list"
say "卸载/恢复 KDE agent: $DEST/scripts/uninstall.sh"
