#!/usr/bin/env bash
# 编译并安装 hx-archguard-agent, 接管当前会话的 polkit agent (原来是 hx-polkit-agent 或 KDE 的)
#
#   scripts/agent-install.sh            装到 ~/.local/lib/hx-archguard (不需要 sudo)
#   scripts/agent-install.sh --system   装到 /usr/lib/hx-archguard (需要 sudo)
#
# 顺序 (一个会话只能有一个 agent):
#   1. 编译, 单元测试, --check 预检; 失败则什么都不改
#   2. 安装程序与用户单元
#   3. 记下现状 -> 停旧 agent -> 启动新的 -> 15 秒内确认注册成功
#   4. 成功才 mask KDE agent, 停用 hx-polkit-agent, 启用新的; 任何失败都回滚:
#      停掉新的, 原来在跑的是本 agent 就换回上一版再启动, 是 hx-polkit-agent 就重新启动它, 否则 unmask 并启动 KDE agent
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${HX_AGENT_BUILD:-/tmp/hxag-build}"
PREFIX="${HX_AGENT_PREFIX:-$HOME/.local/lib/hx-archguard}"
system=0
if [[ "${1:-}" == --system ]]; then
	system=1
	PREFIX=/usr/lib/hx-archguard
fi
CONF="${XDG_CONFIG_HOME:-$HOME/.config}"
UNIT_DIR="$CONF/systemd/user"
KDE=plasma-polkit-agent.service
OLD=hx-polkit-agent.service
OURS=hx-archguard-agent.service
FALLBACK=hx-archguard-agent-fallback.service
READY_LINE="REGISTERED hx-archguard-agent for session"
VERIFY_TIMEOUT="${HX_VERIFY_TIMEOUT:-15}"
KDE_AUTOSTART=polkit-kde-authentication-agent-1.desktop

say() { printf '\033[1m[hx-archguard-agent]\033[0m %s\n' "$*"; }
uctl() { systemctl --user "$@"; }
asroot() { if [[ $system == 1 ]]; then sudo "$@"; else "$@"; fi; }

# ---------- 1. 编译与预检 ----------
if [[ "${HX_SKIP_BUILD:-0}" != 1 ]]; then
	say "编译到 $BUILD"
	extra=()
	[[ -n "${HXUI_SRC:-}" ]] && extra+=("-DFETCHCONTENT_SOURCE_DIR_HXUIQT=$HXUI_SRC")
	nice -n 15 cmake -S "$SRC/agent" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "${extra[@]}"
	nice -n 15 cmake --build "$BUILD" -j "${HX_JOBS:-8}"
	QT_QPA_PLATFORM=offscreen nice -n 15 ctest --test-dir "$BUILD" --output-on-failure
fi
BIN="${HX_AGENT_BIN:-$BUILD/hx-archguard-agent}"
[[ -x "$BIN" ]] || { say "找不到 $BIN, 未做任何改动"; exit 1; }
if [[ "${HX_SKIP_PREFLIGHT:-0}" != 1 ]]; then
	"$BIN" --check || { say "预检失败, 未做任何改动"; exit 1; }
fi

# ---------- 2. 文件与单元 ----------
say "安装到 $PREFIX"
asroot mkdir -p "$PREFIX"
asroot install -m755 "$BIN" "$PREFIX/hx-archguard-agent.new"
if [[ -e "$PREFIX/hx-archguard-agent" ]]; then
	asroot cp -p "$PREFIX/hx-archguard-agent" "$PREFIX/hx-archguard-agent.bak"
fi
asroot mv -f "$PREFIX/hx-archguard-agent.new" "$PREFIX/hx-archguard-agent"
asroot install -m755 "$SRC/scripts/agent-uninstall.sh" "$PREFIX/agent-uninstall.sh"

mkdir -p "$UNIT_DIR" "$HOME/.local/share/applications"
sed "s#^ExecStart=.*#ExecStart=$PREFIX/hx-archguard-agent#" "$SRC/systemd/$OURS" >"$UNIT_DIR/$OURS"
install -m644 "$SRC/systemd/$FALLBACK" "$UNIT_DIR/"
install -m644 "$SRC/data/hx-archguard-agent.desktop" "$HOME/.local/share/applications/"
install -Dm644 "$SRC/data/hx-archguard.png" "$HOME/.local/share/icons/hicolor/256x256/apps/hx-archguard.png"
uctl daemon-reload

# ---------- 3. 切换 ----------
ours_active=0
old_active=0
kde_active=0
uctl is-active --quiet "$OURS" && ours_active=1
uctl is-active --quiet "$OLD" && old_active=1
uctl is-active --quiet "$KDE" && kde_active=1
since="$(date '+%Y-%m-%d %H:%M:%S')"

rollback() {
	trap - ERR INT TERM
	say "注册失败, 回滚…"
	uctl stop "$OURS" 2>/dev/null || true
	if [[ $ours_active == 1 && -e "$PREFIX/hx-archguard-agent.bak" ]]; then
		asroot mv -f "$PREFIX/hx-archguard-agent.bak" "$PREFIX/hx-archguard-agent"
		uctl start "$OURS" || say "警告: 上一版 $OURS 启动失败, 请手动: systemctl --user start $OURS"
	elif [[ $old_active == 1 ]]; then
		uctl disable "$OURS" 2>/dev/null || true
		uctl start "$OLD" || say "警告: $OLD 启动失败, 请手动: systemctl --user start $OLD"
	else
		uctl disable "$OURS" 2>/dev/null || true
		uctl unmask "$KDE" 2>/dev/null || true
		uctl start "$KDE" || say "警告: KDE agent 启动失败, 请手动: systemctl --user start $KDE"
	fi
	say "最近日志:"
	journalctl --user -u "$OURS" --since "$since" --no-pager -n 30 -o cat 2>/dev/null || true
	exit 1
}

# READY_LINE 只在 polkitd 经系统总线接受注册后才打印, 它本身就证明连上了系统总线
registered() {
	uctl is-active --quiet "$OURS" || return 1
	journalctl --user -u "$OURS" --since "$since" --no-pager -o cat 2>/dev/null |
		grep -qF "$READY_LINE"
}

trap rollback ERR INT TERM
[[ $old_active == 1 ]] && { say "停止 $OLD"; uctl stop "$OLD" || true; }
[[ $kde_active == 1 ]] && { say "停止 KDE agent"; uctl stop "$KDE" || true; }
# 单元已在跑时 start 什么都不做, 要 restart 才换上新二进制
start=start
[[ $ours_active == 1 ]] && start=restart
say "$start $OURS"
timeout $((VERIFY_TIMEOUT + 5)) systemctl --user "$start" "$OURS" || rollback

ok=0
for _ in $(seq 1 "$((VERIFY_TIMEOUT * 2))"); do
	if registered; then ok=1; break; fi
	sleep 0.5
done
[[ $ok == 1 ]] || rollback
trap - ERR INT TERM

# ---------- 4. 固化 ----------
say "注册成功, 屏蔽 KDE agent, 停用 $OLD, 开机自启 $OURS"
uctl mask --now "$KDE"
uctl disable "$OLD" 2>/dev/null || true
uctl enable "$OURS"
if [[ -f "/etc/xdg/autostart/$KDE_AUTOSTART" && ! -e "$CONF/autostart/$KDE_AUTOSTART" ]]; then
	mkdir -p "$CONF/autostart"
	printf '[Desktop Entry]\nType=Application\nName=polkit-kde-agent (由 hx-archguard-agent 停用)\nHidden=true\nX-HX-ArchGuard=1\n' \
		>"$CONF/autostart/$KDE_AUTOSTART"
fi
say "完成。管理窗口: 托盘图标; 日志: journalctl --user -u $OURS"
say "卸载并恢复 KDE agent: $PREFIX/agent-uninstall.sh (--to-python 回到 hx-polkit-agent)"
