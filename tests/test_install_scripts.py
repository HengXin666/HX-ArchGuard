"""用假的 systemctl / journalctl / busctl 跑安装与卸载脚本, 验证切换顺序与回滚。"""
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent

SYSTEMCTL = r"""#!/bin/bash
echo "systemctl $*" >> "$FAKE_LOG"
shift  # --user
cmd="$1"; shift
case "$cmd" in
  start)
    if [[ "$1" == hx-polkit-agent.service ]]; then
      [[ "$FAKE_START" == fail ]] && exit 1
      touch "$FAKE_STATE/ours"; rm -f "$FAKE_STATE/kde"
    else touch "$FAKE_STATE/kde"; rm -f "$FAKE_STATE/ours"; fi ;;
  stop) [[ "$1" == hx-polkit-agent.service ]] && rm -f "$FAKE_STATE/ours" || rm -f "$FAKE_STATE/kde" ;;
  is-active)
    [[ "$1" == --quiet ]] && shift
    if [[ "$1" == hx-polkit-agent.service ]]; then [[ -f "$FAKE_STATE/ours" ]]; else [[ -f "$FAKE_STATE/kde" ]]; fi
    exit $? ;;
  show) echo 4242 ;;
  mask) [[ "$1" == --now ]] && rm -f "$FAKE_STATE/kde"; exit 0 ;;
esac
exit 0
"""

JOURNALCTL = r"""#!/bin/bash
[[ "$FAKE_REG" == ok ]] && echo "INFO hx-polkit-agent: REGISTERED hx-polkit-agent for session 2"
exit 0
"""

BUSCTL = r"""#!/bin/bash
echo "busctl $*" >> "$FAKE_LOG"
case "$2" in
  list) echo ":1.7 1 systemd root"; [[ "$FAKE_BUS" == ok ]] && echo ":1.99 4242 python3 hx :1.99 user@1000.service" ;;
  introspect) echo "org.freedesktop.PolicyKit1.AuthenticationAgent interface - - -" ;;
esac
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
    _stub(bindir, "systemctl", SYSTEMCTL)
    _stub(bindir, "journalctl", JOURNALCTL)
    _stub(bindir, "busctl", BUSCTL)
    _stub(bindir, "sleep", "#!/bin/sh\nexit 0\n")
    state = tmp_path / "state"
    state.mkdir()
    (state / "kde").touch()      # KDE agent 正在运行
    home = tmp_path / "home"
    home.mkdir()
    env = dict(os.environ, PATH=f"{bindir}:{os.environ['PATH']}", HOME=str(home),
               XDG_CONFIG_HOME=str(home / ".config"), FAKE_LOG=str(tmp_path / "log"),
               FAKE_STATE=str(state), FAKE_REG="ok", FAKE_BUS="ok", FAKE_START="ok",
               HX_SKIP_PREFLIGHT="1", HX_VERIFY_TIMEOUT="2")
    return tmp_path, env


def _run(script, env, *args):
    return subprocess.run(["bash", str(ROOT / "scripts" / script), *args], env=env,
                          capture_output=True, text=True, timeout=60)


def _log(tmp):
    return (tmp / "log").read_text().splitlines()


def test_install_success_masks_only_after_registration(sandbox):
    tmp, env = sandbox
    r = _run("install.sh", env)
    assert r.returncode == 0, r.stdout + r.stderr
    log = [line for line in _log(tmp) if line.startswith("systemctl")]
    i_stop = log.index("systemctl --user stop plasma-polkit-agent.service")
    i_start = log.index("systemctl --user start hx-polkit-agent.service")
    i_mask = log.index("systemctl --user mask --now plasma-polkit-agent.service")
    assert i_stop < i_start < i_mask
    assert "systemctl --user enable hx-polkit-agent.service" in log
    assert "systemctl --user unmask plasma-polkit-agent.service" not in log
    home = Path(env["HOME"])
    assert (home / ".local/share/hx-polkit-agent/bin/hx-polkit-agent").exists()
    assert (home / ".config/systemd/user/hx-polkit-agent.service").exists()
    assert not list((home / ".local/share/hx-polkit-agent").rglob("__pycache__"))
    assert (home / ".local/share/applications/hx-polkit-agent.desktop").exists()
    assert (home / ".local/share/icons/hicolor/256x256/apps/hx-archguard.png").exists()


@pytest.mark.parametrize("failure", [{"FAKE_REG": "no"}, {"FAKE_BUS": "no"}, {"FAKE_START": "fail"}])
def test_install_rolls_back(sandbox, failure):
    tmp, env = sandbox
    env.update(failure)
    r = _run("install.sh", env)
    assert r.returncode == 1
    log = _log(tmp)
    assert not any("mask --now" in line for line in log)
    assert "systemctl --user unmask plasma-polkit-agent.service" in log
    assert log[-1] == "systemctl --user start plasma-polkit-agent.service" or \
        "systemctl --user start plasma-polkit-agent.service" in log
    assert (tmp / "state" / "kde").exists() and not (tmp / "state" / "ours").exists()
    assert "回滚" in r.stdout


def test_uninstall_restores_kde(sandbox):
    tmp, env = sandbox
    assert _run("install.sh", env).returncode == 0
    r = _run("uninstall.sh", env)
    assert r.returncode == 0, r.stdout + r.stderr
    log = _log(tmp)
    i_dis = log.index("systemctl --user disable --now hx-polkit-agent.service")
    i_unmask = max(i for i, line in enumerate(log) if line == "systemctl --user unmask plasma-polkit-agent.service")
    assert i_dis < i_unmask
    assert (tmp / "state" / "kde").exists()
    home = Path(env["HOME"])
    assert not (home / ".local/share/hx-polkit-agent").exists()
    assert not (home / ".config/systemd/user/hx-polkit-agent.service").exists()
    assert not (home / ".local/share/applications/hx-polkit-agent.desktop").exists()
    assert not (home / ".local/share/icons/hicolor/256x256/apps/hx-archguard.png").exists()
