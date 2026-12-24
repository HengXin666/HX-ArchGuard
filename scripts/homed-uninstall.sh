#!/usr/bin/env bash
# Stops and removes hx-archguard-homed; --purge also removes config and rules
set -euo pipefail

if [ "$(id -u)" != 0 ]; then
	exec sudo "$0" "$@"
fi

systemctl disable --now hx-archguard-homed.service 2>/dev/null || true
rm -f /etc/systemd/system/hx-archguard-homed.service \
	/usr/lib/hx-archguard/hx-archguard-homed \
	/usr/local/bin/hx-archguard \
	/etc/dbus-1/system.d/org.hx.ArchGuard1.conf \
	/usr/share/polkit-1/actions/org.hx.archguard.policy
rmdir /usr/lib/hx-archguard 2>/dev/null || true
systemctl daemon-reload
busctl call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus ReloadConfig || true
if [ "${1:-}" = --purge ]; then
	rm -rf /etc/hx-archguard /var/lib/hx-archguard
fi
echo "hx-archguard-homed removed"
