#!/usr/bin/env bash
# The homed <-> agent D-Bus contract without BPF or root: the daemon reads fake events from a fifo, runs on a
# private dbus-daemon, and both the CLI agent (pytest) and the Qt agent backend (ctest dbus_guard) talk to it
set -euo pipefail

REPO=$(cd "$(dirname "$0")/.." && pwd)
O=${O:-/tmp/hx-archguard-homed-fake}
B=${B:-/tmp/hxag-build}

nice -n 15 make -s -C "$REPO/homed" O="$O" fake test
python3 -m pytest -q "$REPO/tests/test_homed_bus.py"
if [ -x "$B/test_dbus_guard" ]; then
	HXAG_FAKE_HOMED="$O/hx-archguard-homed-fake" ctest --test-dir "$B" -R dbus_guard --output-on-failure
else
	echo "skip the Qt side: build the agent into $B first (docs/agent.md)" >&2
fi
