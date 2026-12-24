#!/usr/bin/env bash
# Builds and installs hx-archguard-homed as a system service; rolls back if it does not come up
set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
O=${O:-/tmp/hx-archguard-homed-build}

if [ "$(id -u)" != 0 ]; then
	nice -n 15 make -s -C "$REPO/homed" O="$O" all test
	exec sudo O="$O" HG_USER="${HG_USER:-$(id -un)}" HG_ALLOW_ENFORCE="${HG_ALLOW_ENFORCE:-}" "$0" "$@"
fi

HG_USER=${HG_USER:-${SUDO_USER:-}}
[ -n "$HG_USER" ] || { echo "set HG_USER to the user whose home is guarded" >&2; exit 2; }
for f in hx-archguard-homed hx-archguard; do
	[ -x "$O/$f" ] || { echo "missing $O/$f; run make in homed/ first" >&2; exit 1; }
done

install -Dm755 "$O/hx-archguard-homed" /usr/lib/hx-archguard/hx-archguard-homed
install -Dm755 "$O/hx-archguard" /usr/local/bin/hx-archguard
install -Dm644 "$REPO/data/org.hx.ArchGuard1.conf" /etc/dbus-1/system.d/org.hx.ArchGuard1.conf
install -Dm644 "$REPO/data/org.hx.archguard.policy" /usr/share/polkit-1/actions/org.hx.archguard.policy
install -Dm644 "$REPO/systemd/hx-archguard-homed.service" /etc/systemd/system/hx-archguard-homed.service
if [ ! -e /etc/hx-archguard/homed.conf ]; then
	install -d -m755 /etc/hx-archguard
	sed "s/^user = .*/user = $HG_USER/" "$REPO/data/homed.conf" >/etc/hx-archguard/homed.conf
	chmod 644 /etc/hx-archguard/homed.conf
fi

check=$(/usr/lib/hx-archguard/hx-archguard-homed --check --config /etc/hx-archguard/homed.conf)
echo "config: $check"
case "$check" in
*mode=enforce*)
	if [ "${HG_ALLOW_ENFORCE:-}" != 1 ]; then
		echo "config asks for enforce; refusing without HG_ALLOW_ENFORCE=1" >&2
		exit 1
	fi
	;;
esac

busctl call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus ReloadConfig
systemctl daemon-reload

rollback() {
	echo "service did not come up; rolling back" >&2
	systemctl disable --now hx-archguard-homed.service || true
	journalctl -u hx-archguard-homed.service -n 30 --no-pager >&2 || true
	exit 1
}

systemctl enable --now hx-archguard-homed.service || rollback
for _ in $(seq 50); do
	/usr/local/bin/hx-archguard mode >/dev/null 2>&1 && break
	sleep 0.2
done
mode=$(/usr/local/bin/hx-archguard mode 2>/dev/null) || rollback
echo "hx-archguard-homed running; target $(/usr/local/bin/hx-archguard target), mode $mode"
