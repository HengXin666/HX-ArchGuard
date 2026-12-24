#!/usr/bin/env bash
# Runs the daemon against a scratch directory under /tmp and checks audit, enforce, rules and stop
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
O=${O:-/tmp/hx-archguard-homed-build}

if [ "$(id -u)" != 0 ]; then
	nice -n 15 make -s -C "$REPO/homed" O="$O" all test || exit 1
	exec sudo -n O="$O" SELFTEST_USER="$(id -un)" "$0" "$@"
fi

DAEMON=$O/hx-archguard-homed
CLI=$O/hx-archguard
TUSER=${SELFTEST_USER:-${SUDO_USER:-nobody}}
WORK=$(mktemp -d /tmp/hx-archguard-selftest.XXXXXX)
T=$WORK/target
PASS=0
FAIL=0
DPID=
BPID=
APID=

cleanup() {
	[ -n "$APID" ] && kill "$APID" 2>/dev/null
	[ -n "$DPID" ] && kill "$DPID" 2>/dev/null && wait "$DPID" 2>/dev/null
	[ -n "$BPID" ] && kill "$BPID" 2>/dev/null
	rm -rf "$WORK"
}
trap cleanup EXIT

ok() { PASS=$((PASS + 1)); echo "PASS $*"; }
bad() { FAIL=$((FAIL + 1)); echo "FAIL $*"; }

# expect_ok DESC PATH CMD...: command succeeds and PATH exists afterwards
expect_ok() {
	local desc=$1 path=$2
	shift 2
	if "$@" 2>/dev/null && [ -e "$path" -o -L "$path" ]; then ok "$desc"; else bad "$desc"; fi
}

# expect_block DESC PATH CMD...: command fails and PATH does not exist
expect_block() {
	local desc=$1 path=$2
	shift 2
	if ! "$@" 2>/dev/null && ! [ -e "$path" -o -L "$path" ]; then ok "$desc"; else bad "$desc"; fi
}

cli() { "$CLI" --bus-address "$ADDR" "$@"; }

# agent [--no-ack]: a headless session agent that answers (or ignores) denied events
agent() {
	[ -n "$APID" ] && kill "$APID" 2>/dev/null && wait "$APID" 2>/dev/null
	cli watch "$@" >>"$WORK/agent.log" 2>&1 &
	APID=$!
	sleep 0.3
}

agent_stop() {
	[ -n "$APID" ] && kill "$APID" 2>/dev/null && wait "$APID" 2>/dev/null
	APID=
}

wait_mode() {
	for _ in $(seq 50); do [ "$(cli mode)" = "$1" ] && return 0; sleep 0.1; done
	return 1
}

expect_event() {
	local desc=$1 re=$2
	sleep 0.3
	if cli events -n 500 | grep -Eq -- "$re"; then ok "$desc"; else bad "$desc"; fi
}

chmod 711 "$WORK"
mkdir -p "$T/sub"
chmod 1777 "$T"
echo old >"$T/existing"
chmod 666 "$T/existing"
mkdir "$WORK/outside"
cat >"$WORK/bus.conf" <<CONF
<busconfig>
  <type>custom</type>
  <listen>unix:path=$WORK/bus</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
CONF
cat >"$WORK/homed.conf" <<CONF
target = $T
mode = audit
rules = $WORK/rules.json
agent_timeout = 1
CONF

dbus-daemon --config-file="$WORK/bus.conf" --nofork --nopidfile &
BPID=$!
ADDR=unix:path=$WORK/bus
for _ in $(seq 50); do [ -S "$WORK/bus" ] && break; sleep 0.1; done

echo "== target $T, build $O, unprivileged user $TUSER"
"$DAEMON" --config "$WORK/homed.conf" --bus-address "$ADDR" --no-polkit &
DPID=$!
for _ in $(seq 100); do cli mode >/dev/null 2>&1 && break; sleep 0.1; done
[ "$(cli mode)" = audit ] && ok "daemon up in audit mode" || bad "daemon up in audit mode"

echo "== audit: report, never block"
expect_ok "audit mkdir allowed" "$T/a_dir" mkdir "$T/a_dir"
expect_ok "audit touch allowed" "$T/a_file" touch "$T/a_file"
expect_ok "audit unprivileged mkdir allowed" "$T/a_user" runuser -u "$TUSER" -- mkdir "$T/a_user"
expect_event "audit reports mkdir as would-deny" "would-deny +mkdir +a_dir "
expect_event "audit reports create as would-deny" "would-deny +create +a_file "
expect_event "audit reports uid of unprivileged user" "mkdir +a_user .*uid=$(id -u "$TUSER")\$"
expect_event "event carries exe path" "a_dir .*exe=/usr/bin/mkdir "

echo "== enforce without a session agent only records"
cli mode enforce
wait_mode "enforce (effective audit: no session agent)" && ok "no agent: effective audit" || bad "no agent: effective audit"
expect_ok "no agent: mkdir allowed" "$T/n_dir" mkdir "$T/n_dir"
expect_event "no agent: reported as would-deny" "would-deny +mkdir +n_dir "

echo "== enforce: only new entries in the target root are blocked"
agent
wait_mode enforce && ok "agent registered: enforce" || bad "agent registered: enforce"
expect_block "mkdir blocked" "$T/b_dir" mkdir "$T/b_dir"
expect_block "touch (O_CREAT) blocked" "$T/b_file" touch "$T/b_file"
expect_block "shell redirect create blocked" "$T/b_redir" sh -c "echo x > '$T/b_redir'"
expect_block "unprivileged mkdir blocked" "$T/b_user" runuser -u "$TUSER" -- mkdir "$T/b_user"
expect_block "symlink blocked" "$T/b_sym" ln -s /etc/hostname "$T/b_sym"
expect_block "hard link blocked" "$T/b_hard" ln "$T/existing" "$T/b_hard"
expect_block "mkfifo blocked" "$T/b_fifo" mkfifo "$T/b_fifo"
echo x >"$T/sub/moveme"
expect_block "rename to a new name blocked" "$T/b_moved" mv "$T/sub/moveme" "$T/b_moved"
expect_block "rename within root to a new name blocked" "$T/b_renamed" mv "$T/a_file" "$T/b_renamed"
echo new >"$T/sub/replacement"
if mv "$T/sub/replacement" "$T/existing" && grep -q new "$T/existing"; then
	ok "rename over an existing entry allowed"
else
	bad "rename over an existing entry allowed"
fi
if echo more >>"$T/existing"; then ok "append to existing file allowed"; else bad "append to existing file allowed"; fi
expect_ok "mkdir inside existing subdir allowed" "$T/sub/deep" mkdir "$T/sub/deep"
expect_ok "create inside existing subdir allowed" "$T/sub/file" touch "$T/sub/file"
expect_ok "create inside nested subdir allowed" "$T/sub/deep/x" sh -c "echo x > '$T/sub/deep/x'"
expect_ok "outside the target unaffected" "$WORK/outside/x" mkdir "$WORK/outside/x"
expect_ok "sibling of target unaffected" "$WORK/sibling" mkdir "$WORK/sibling"
expect_event "enforce reports denied mkdir" "denied +mkdir +b_dir "
expect_event "enforce reports denied symlink" "denied +symlink +b_sym "
expect_event "enforce reports denied link" "denied +link +b_hard "
expect_event "enforce reports denied rename" "denied +rename +b_moved "
expect_event "enforce reports denied mknod" "denied +mknod +b_fifo "

echo "== rules"
MK=$(readlink -f /usr/bin/mkdir)
ID1=$(cli allow "$MK" 'okdir*')
[ -n "$ID1" ] && ok "allow rule added ($ID1)" || bad "allow rule added"
expect_ok "allowed prefix for mkdir" "$T/okdir1" mkdir "$T/okdir1"
expect_block "same prefix for another exe still blocked" "$T/okdir_t" touch "$T/okdir_t"
expect_block "other name for mkdir still blocked" "$T/nodir" mkdir "$T/nodir"
cli allow '*' tfile >/dev/null && ok "any-exe exact rule added" || bad "any-exe exact rule added"
expect_ok "any-exe exact name allowed" "$T/tfile" touch "$T/tfile"
expect_block "exact name does not act as prefix" "$T/tfile2" touch "$T/tfile2"
ID3=$(cli deny "$MK" okdirbad)
expect_block "deny rule beats allow prefix" "$T/okdirbad" mkdir "$T/okdirbad"
expect_event "allowed event reported" "allowed +mkdir +okdir1 "
grep -q '"okdir\*"' "$WORK/rules.json" && ok "rules persisted" || bad "rules persisted"
[ "$(cli rules | wc -l)" = 3 ] && ok "rules listed" || bad "rules listed"
cli rm "$ID1" && ok "rule removed" || bad "rule removed"
expect_block "removed rule no longer allows" "$T/okdir2" mkdir "$T/okdir2"
cli allow /nonexistent/bin x >/dev/null 2>&1 && bad "bad exe rejected" || ok "bad exe rejected"
cli allow '*' 'a/b' >/dev/null 2>&1 && bad "bad pattern rejected" || ok "bad pattern rejected"
cli mode bogus >/dev/null 2>&1 && bad "bad mode rejected" || ok "bad mode rejected"
cli rm "$ID3" >/dev/null

echo "== agent that stops answering"
agent --no-ack
wait_mode enforce || bad "silent agent registered"
expect_block "silent agent: first create blocked" "$T/s_dir" mkdir "$T/s_dir"
wait_mode "enforce (effective audit: session agent did not answer)" && ok "silent agent: falls back after agent_timeout" ||
	bad "silent agent: falls back after agent_timeout"
expect_ok "silent agent: then allowed" "$T/s_dir2" mkdir "$T/s_dir2"
agent_stop
wait_mode "enforce (effective audit: no session agent)" && ok "agent gone: effective audit" || bad "agent gone: effective audit"
agent
wait_mode enforce && ok "agent back: enforce" || bad "agent back: enforce"

echo "== rollback"
cli mode audit --persist --config "$WORK/homed.conf" >/dev/null && [ "$(cli mode)" = audit ] &&
	grep -qx 'mode = audit' "$WORK/homed.conf" && ok "mode audit --persist" || bad "mode audit --persist"
expect_ok "audit after rollback" "$T/r_dir" mkdir "$T/r_dir"

echo "== off and back"
cli mode off
expect_ok "mode off does not block" "$T/off_dir" mkdir "$T/off_dir"
cli mode enforce
expect_block "enforce again blocks" "$T/c_dir" mkdir "$T/c_dir"

agent_stop

echo "== stop removes all effect"
kill "$DPID"
wait "$DPID"
rc=$?
DPID=
[ "$rc" = 0 ] && ok "daemon exited cleanly" || bad "daemon exited cleanly (rc=$rc)"
expect_ok "mkdir after stop" "$T/after_dir" mkdir "$T/after_dir"
expect_ok "touch after stop" "$T/after_file" touch "$T/after_file"
expect_ok "symlink after stop" "$T/after_sym" ln -s x "$T/after_sym"

echo "== $PASS passed, $FAIL failed"
[ "$FAIL" = 0 ]
