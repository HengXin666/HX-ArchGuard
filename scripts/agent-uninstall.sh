#!/usr/bin/env bash
# 卸载 hx-archguard-agent 并恢复一个授权代理
#   (默认)        恢复 KDE 的 polkit agent
#   --to-python   改为启用 hx-polkit-agent (Python 版, 需要它的用户单元还在)
#   --purge       同时删除本程序的状态 (~/.local/state/hx-archguard, ~/.config/hx-archguard);
#                 记忆授权与保存的密码和 hx-polkit-agent 共用, 不删
set -euo pipefail

CONF="${XDG_CONFIG_HOME:-$HOME/.config}"
STATE="${XDG_STATE_HOME:-$HOME/.local/state}"
UNIT_DIR="$CONF/systemd/user"
KDE=plasma-polkit-agent.service
OLD=hx-polkit-agent.service
OURS=hx-archguard-agent.service
FALLBACK=hx-archguard-agent-fallback.service
KDE_AUTOSTART=polkit-kde-authentication-agent-1.desktop
to_python=0
purge=0
for a in "$@"; do
	case "$a" in
	--to-python) to_python=1 ;;
	--purge) purge=1 ;;
	*) echo "未知参数: $a" >&2; exit 2 ;;
	esac
done

say() { printf '\033[1m[hx-archguard-agent]\033[0m %s\n' "$*"; }
uctl() { systemctl --user "$@"; }

prefix=""
if [[ -f "$UNIT_DIR/$OURS" ]]; then
	exe="$(sed -n 's/^ExecStart=//p' "$UNIT_DIR/$OURS" | head -n1)"
	prefix="$(dirname "$exe")"
fi

say "停止并禁用 $OURS"
uctl disable --now "$OURS" 2>/dev/null || true
uctl reset-failed "$OURS" 2>/dev/null || true

restored=0
if [[ $to_python == 1 ]] && [[ -f "$UNIT_DIR/$OLD" ]]; then
	say "启用 $OLD"
	if uctl enable --now "$OLD" && uctl is-active --quiet "$OLD"; then restored=1; fi
	[[ $restored == 1 ]] || say "警告: $OLD 没有起来, 改为恢复 KDE agent"
fi
if [[ $restored == 0 ]]; then
	say "恢复 KDE agent ($KDE)"
	uctl unmask "$KDE" || true
	if [[ -f "$CONF/autostart/$KDE_AUTOSTART" ]] && grep -q '^X-HX-ArchGuard=1' "$CONF/autostart/$KDE_AUTOSTART"; then
		rm -f "$CONF/autostart/$KDE_AUTOSTART"
	fi
	uctl daemon-reload
	if uctl start "$KDE" && uctl is-active --quiet "$KDE"; then
		say "KDE agent 已运行"
	else
		say "警告: KDE agent 未能启动, 请检查: systemctl --user status $KDE"
	fi
fi

rm -f "$UNIT_DIR/$OURS" "$UNIT_DIR/$FALLBACK" "$HOME/.local/share/applications/hx-archguard-agent.desktop"
# 图标两个代理共用: 另一个的 desktop 文件还在就留着
[[ -e "$HOME/.local/share/applications/hx-polkit-agent.desktop" ]] ||
	rm -f "$HOME/.local/share/icons/hicolor/256x256/apps/hx-archguard.png"
uctl daemon-reload

# 只删本程序的文件: /usr/lib/hx-archguard 里还有 hx-archguard-homed
if [[ -n "$prefix" && -d "$prefix" ]]; then
	run=()
	[[ -w "$prefix" ]] || run=(sudo)
	"${run[@]}" rm -f "$prefix/hx-archguard-agent" "$prefix/hx-archguard-agent.bak" "$prefix/agent-uninstall.sh"
	"${run[@]}" rmdir "$prefix" 2>/dev/null || true
fi
if [[ $purge == 1 ]]; then
	rm -rf "$STATE/hx-archguard" "$CONF/hx-archguard"
fi
say "已卸载"
