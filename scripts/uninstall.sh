#!/usr/bin/env bash
# 卸载 hx-polkit-agent, 恢复 KDE 的 polkit agent。
#   --purge  同时删除记忆授权、用户规则和 Secret Service 里保存的密码
set -euo pipefail

DEST="${HX_POLKIT_DEST:-$HOME/.local/share/hx-polkit-agent}"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}"
UNIT_DIR="$CONF/systemd/user"
KDE=plasma-polkit-agent.service
OURS=hx-polkit-agent.service
FALLBACK=hx-polkit-agent-fallback.service
KDE_AUTOSTART=polkit-kde-authentication-agent-1.desktop
purge=0
[[ "${1:-}" == --purge ]] && purge=1

say() { printf '\033[1m[hx-polkit-agent]\033[0m %s\n' "$*"; }
uctl() { systemctl --user "$@"; }

say "停止并禁用 $OURS"
uctl disable --now "$OURS" 2>/dev/null || true
uctl reset-failed "$OURS" 2>/dev/null || true

say "恢复 KDE agent ($KDE)"
uctl unmask "$KDE" || true
if [[ -f "$CONF/autostart/$KDE_AUTOSTART" ]] && grep -q '^X-HX-Polkit-Agent=1' "$CONF/autostart/$KDE_AUTOSTART"; then
    rm -f "$CONF/autostart/$KDE_AUTOSTART"
fi
uctl daemon-reload
if uctl start "$KDE" && uctl is-active --quiet "$KDE"; then
    say "KDE agent 已运行"
else
    say "警告: KDE agent 未能启动, 请检查: systemctl --user status $KDE"
fi

rm -f "$UNIT_DIR/$OURS" "$UNIT_DIR/$FALLBACK" "$HOME/.local/share/applications/hx-polkit-agent.desktop"
# 图标两个代理共用: 另一个的 desktop 文件还在就留着
[[ -e "$HOME/.local/share/applications/hx-archguard-agent.desktop" ]] ||
    rm -f "$HOME/.local/share/icons/hicolor/256x256/apps/hx-archguard.png"
uctl daemon-reload

if [[ $purge == 1 ]]; then
    say "删除记忆授权、规则和保存的密码"
    command -v secret-tool >/dev/null && \
        secret-tool clear application hx-polkit-agent kind login-password user "$(id -un)" || true
    rm -rf "$CONF/hx-polkit-agent"
fi
rm -rf "$DEST" "$DEST.bak"
say "已卸载"
