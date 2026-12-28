#!/usr/bin/env bash
# 演示数据截图: 卡片与管理窗口的亮暗主题. 在 Xvfb 里跑, HOME 与 XDG 目录全部指向临时目录,
# 不连 polkit, 不连会话总线, 不碰真实的 ~/.config
#   scripts/agent-shots.sh [输出目录]     (默认 /tmp/hxag-shots; 程序默认取 /tmp/hxag-build)
set -euo pipefail

BIN="${HX_AGENT_BIN:-${HX_AGENT_BUILD:-/tmp/hxag-build}/hx-archguard-agent}"
OUT="${1:-/tmp/hxag-shots}"
[[ -x "$BIN" ]] || { echo "找不到 $BIN, 先编译 (scripts/agent-install.sh 的第 1 步或 cmake)" >&2; exit 1; }
command -v xvfb-run >/dev/null || { echo "需要 xvfb-run (xorg-server-xvfb)" >&2; exit 1; }

# the demo requesters' icons (agent/shots/share), found like any app icon on XDG_DATA_DIRS
DEMO_SHARE="$(cd "$(dirname "$0")/../agent/shots/share" && pwd)"
SANDBOX="$(mktemp -d /tmp/hxag-shot-home.XXXXXX)"
trap 'rm -rf "$SANDBOX"' EXIT
mkdir -p "$SANDBOX/home" "$SANDBOX/config" "$SANDBOX/data" "$SANDBOX/state" "$SANDBOX/cache" "$SANDBOX/run"
chmod 700 "$SANDBOX/run"
mkdir -p "$OUT"
rm -f "$OUT"/*.png

env -i PATH="$PATH" LANG="${LANG:-zh_CN.UTF-8}" \
	HOME="$SANDBOX/home" USER="${USER:-hx}" \
	XDG_CONFIG_HOME="$SANDBOX/config" XDG_DATA_HOME="$SANDBOX/data" XDG_STATE_HOME="$SANDBOX/state" \
	XDG_CACHE_HOME="$SANDBOX/cache" XDG_RUNTIME_DIR="$SANDBOX/run" XDG_DATA_DIRS="$DEMO_SHARE:/usr/share" \
	DBUS_SESSION_BUS_ADDRESS="unix:path=$SANDBOX/run/no-bus" \
	QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME= QT_QUICK_CONTROLS_STYLE=Basic HXUI_REDUCED_MOTION=1 \
	nice -n 15 xvfb-run -a -s "-screen 0 1600x1200x24" \
	"$BIN" --mock --no-notice --screenshot-dir "$OUT"
ls -1 "$OUT"/*.png
