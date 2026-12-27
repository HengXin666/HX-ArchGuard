"""用假的 systemctl / journalctl 跑 agent-install.sh 与 agent-uninstall.sh, 验证切换顺序与回滚。"""
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
OURS, OLD, KDE = "hx-archguard-agent.service", "hx-polkit-agent.service", "plasma-polkit-agent.service"

# 每个单元一个状态文件: active / enabled / masked
SYSTEMCTL = r"""#!/bin/bash
echo "systemctl $*" >> "$FAKE_LOG"
shift  # --user
cmd="$1"; shift
now=0; quiet=0; units=()
for a in "$@"; do
  case "$a" in --now) now=1 ;; --quiet) quiet=1 ;; -p|MainPID|--value) ;; *) units+=("$a") ;; esac
done
u="${units[0]:-}"
S="$FAKE_STATE"
case "$cmd" in
  start|restart)
    [[ -f "$S/$u.masked" ]] && exit 1
    if [[ "$u" == hx-archguard-agent.service && "$FAKE_START" == fail ]]; then exit 1; fi
    touch "$S/$u.active" ;;
  stop) rm -f "$S/$u.active" ;;
  is-active) [[ -f "$S/$u.active" ]]; exit $? ;;
  show) echo 4242 ;;
  mask) touch "$S/$u.masked"; [[ $now == 1 ]] && rm -f "$S/$u.active"; exit 0 ;;
  unmask) rm -f "$S/$u.masked" ;;
  enable) touch "$S/$u.enabled"; [[ $now == 1 ]] && touch "$S/$u.active"; exit 0 ;;
  disable) rm -f "$S/$u.enabled"; [[ $now == 1 ]] && rm -f "$S/$u.active"; exit 0 ;;
esac
exit 0
"""

JOURNALCTL = r"""#!/bin/bash
[[ "$FAKE_REG" == ok ]] && echo "hx.archguard.agent: REGISTERED hx-archguard-agent for session 2"
exit 0
"""

def _stub(d: Path, name: str, body: str):
    p = d / name
    p.write_text(body)
    p.chmod(0o755)


@pytest.fixture
def sandbox(tmp_path):
    bindir = tmp_path / "bin"
    bindir.mkdir()
    for name, body in (("systemctl", SYSTEMCTL), ("journalctl", JOURNALCTL)):
        _stub(bindir, name, body)
    _stub(bindir, "sleep", "#!/bin/sh\nexit 0\n")
    _stub(tmp_path, "fake-agent", "#!/bin/sh\nexit 0\n")
    state = tmp_path / "state"
    state.mkdir()
    # 机主现状: hx-polkit-agent 已启用但没在跑, KDE agent 已 mask
    (state / f"{OLD}.enabled").touch()
    (state / f"{KDE}.masked").touch()
    home = tmp_path / "home"
    home.mkdir()
    env = dict(os.environ, PATH=f"{bindir}:{os.environ['PATH']}", HOME=str(home),
               XDG_CONFIG_HOME=str(home / ".config"), XDG_STATE_HOME=str(home / ".local/state"),
               FAKE_LOG=str(tmp_path / "log"), FAKE_STATE=str(state), FAKE_REG="ok",
               FAKE_START="ok", HX_SKIP_BUILD="1", HX_SKIP_PREFLIGHT="1", HX_VERIFY_TIMEOUT="2",
               HX_AGENT_BIN=str(tmp_path / "fake-agent"))
    return tmp_path, env


def _run(script, env, *args):
    return subprocess.run(["bash", str(ROOT / "scripts" / script), *args], env=env,
                          capture_output=True, text=True, timeout=60)


def _log(tmp):
    return (tmp / "log").read_text().splitlines()


def test_install_success_masks_only_after_registration(sandbox):
    tmp, env = sandbox
    r = _run("agent-install.sh", env)
    assert r.returncode == 0, r.stdout + r.stderr
    log = _log(tmp)
    i_start = log.index(f"systemctl --user start {OURS}")
    i_mask = log.index(f"systemctl --user mask --now {KDE}")
    assert i_start < i_mask
    assert log.index(f"systemctl --user disable {OLD}") > i_start
    assert f"systemctl --user enable {OURS}" in log
    assert f"systemctl --user unmask {KDE}" not in log
    home = Path(env["HOME"])
    unit = (home / ".config/systemd/user" / OURS).read_text()
    assert f"ExecStart={home}/.local/lib/hx-archguard/hx-archguard-agent" in unit
    assert (home / ".local/lib/hx-archguard/hx-archguard-agent").exists()
    assert (home / ".local/lib/hx-archguard/agent-uninstall.sh").exists()
    state = tmp / "state"
    assert (state / f"{OURS}.active").exists() and not (state / f"{OLD}.enabled").exists()


def test_install_stops_running_old_agent_first(sandbox):
    tmp, env = sandbox
    (tmp / "state" / f"{OLD}.active").touch()
    assert _run("agent-install.sh", env).returncode == 0
    log = _log(tmp)
    assert log.index(f"systemctl --user stop {OLD}") < log.index(f"systemctl --user start {OURS}")


@pytest.mark.parametrize("failure", [{"FAKE_REG": "no"}, {"FAKE_START": "fail"}])
def test_install_rolls_back_to_kde_when_nothing_ran(sandbox, failure):
    tmp, env = sandbox
    env.update(failure)
    r = _run("agent-install.sh", env)
    assert r.returncode == 1
    log = _log(tmp)
    assert not any("mask --now" in line for line in log)
    assert f"systemctl --user unmask {KDE}" in log
    state = tmp / "state"
    assert (state / f"{KDE}.active").exists() and not (state / f"{OURS}.active").exists()
    assert (state / f"{OLD}.enabled").exists()   # 回滚不动 Python agent 的启用状态
    assert "回滚" in r.stdout


def test_install_rolls_back_to_running_python_agent(sandbox):
    tmp, env = sandbox
    (tmp / "state" / f"{OLD}.active").touch()
    env["FAKE_REG"] = "no"
    assert _run("agent-install.sh", env).returncode == 1
    log = _log(tmp)
    assert log[-1] == f"systemctl --user start {OLD}" or f"systemctl --user start {OLD}" in log
    assert f"systemctl --user unmask {KDE}" not in log
    assert (tmp / "state" / f"{OLD}.active").exists()


def _running_ours(tmp, env):
    lib = Path(env["HOME"]) / ".local/lib/hx-archguard"
    lib.mkdir(parents=True)
    (lib / "hx-archguard-agent").write_text("previous")
    (tmp / "state" / f"{OURS}.active").touch()
    (tmp / "state" / f"{OURS}.enabled").touch()
    return lib / "hx-archguard-agent"


def test_reinstall_restarts_running_agent(sandbox):
    tmp, env = sandbox
    _running_ours(tmp, env)
    r = _run("agent-install.sh", env)
    assert r.returncode == 0, r.stdout + r.stderr
    log = _log(tmp)
    assert f"systemctl --user restart {OURS}" in log
    assert f"systemctl --user start {OURS}" not in log


def test_reinstall_rolls_back_to_previous_binary(sandbox):
    tmp, env = sandbox
    binary = _running_ours(tmp, env)
    env["FAKE_REG"] = "no"
    r = _run("agent-install.sh", env)
    assert r.returncode == 1
    assert binary.read_text() == "previous"
    log = _log(tmp)
    assert f"systemctl --user unmask {KDE}" not in log
    assert f"systemctl --user disable {OURS}" not in log
    state = tmp / "state"
    assert (state / f"{OURS}.active").exists() and (state / f"{OURS}.enabled").exists()
    assert not (state / f"{KDE}.active").exists()


def test_missing_binary_changes_nothing(sandbox):
    tmp, env = sandbox
    env["HX_AGENT_BIN"] = str(tmp / "nope")
    r = _run("agent-install.sh", env)
    assert r.returncode == 1
    assert not (tmp / "log").exists()


def test_uninstall_restores_kde_and_keeps_homed(sandbox):
    tmp, env = sandbox
    assert _run("agent-install.sh", env).returncode == 0
    home = Path(env["HOME"])
    other = home / ".local/lib/hx-archguard/hx-archguard-homed"
    other.write_text("x")
    r = _run("agent-uninstall.sh", env)
    assert r.returncode == 0, r.stdout + r.stderr
    log = _log(tmp)
    i_dis = log.index(f"systemctl --user disable --now {OURS}")
    i_unmask = max(i for i, line in enumerate(log) if line == f"systemctl --user unmask {KDE}")
    assert i_dis < i_unmask
    assert (tmp / "state" / f"{KDE}.active").exists()
    assert not (home / ".config/systemd/user" / OURS).exists()
    assert not (home / ".local/lib/hx-archguard/hx-archguard-agent").exists()
    assert other.exists()


def test_uninstall_to_python(sandbox):
    tmp, env = sandbox
    assert _run("agent-install.sh", env).returncode == 0
    unit_dir = Path(env["XDG_CONFIG_HOME"]) / "systemd/user"
    (unit_dir / OLD).write_text("[Unit]\n")
    r = _run("agent-uninstall.sh", env, "--to-python")
    assert r.returncode == 0, r.stdout + r.stderr
    log = _log(tmp)
    assert f"systemctl --user enable --now {OLD}" in log
    assert f"systemctl --user unmask {KDE}" not in log
    assert (tmp / "state" / f"{OLD}.active").exists()
