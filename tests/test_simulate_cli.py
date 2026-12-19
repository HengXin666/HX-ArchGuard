import os
from pathlib import Path

from hx_polkit_agent import cli
from hx_polkit_agent.secrets_store import SecretToolStore
from hx_polkit_agent.simulate import run_script

ROOT = Path(__file__).resolve().parent.parent


def test_example_script(tmp_path):
    import json
    script = json.loads((ROOT / "examples" / "simulate.json").read_text())
    lines = []
    res = run_script(script, approvals_path=tmp_path / "a.json", out=lines.append, home="/home/hx")
    assert res == ["authorized", "authorized", "authorized", "timeout", "denied"]
    assert any("(静默)" in line for line in lines)
    assert not any("总是允许" in line for line in lines if "高风险" in line)


def test_classify_cli(capsys, monkeypatch, tmp_path):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path))
    assert cli.main(["classify", "org.freedesktop.fwupd.update-internal"]) == 0
    assert "高风险" in capsys.readouterr().out
    assert cli.main(["classify", "org.freedesktop.NetworkManager.wifi.scan"]) == 0
    assert "普通" in capsys.readouterr().out


class Run:
    def __init__(self, rc=0, out=b""):
        self.calls = []
        self.rc, self.out = rc, out

    def __call__(self, argv, **kw):
        self.calls.append((argv, kw))
        return type("P", (), {"returncode": self.rc, "stdout": self.out})()


def test_secret_tool_password_only_on_stdin():
    run = Run()
    s = SecretToolStore(tool="secret-tool", runner=run)
    assert s.store("hx", "pa ss\n")
    argv, kw = run.calls[0]
    assert "pa ss\n" not in " ".join(argv) and kw["input"] == b"pa ss\n"
    assert argv[:2] == ["secret-tool", "store"] and any(a.startswith("--label=") for a in argv)
    run.out = b"pw"
    assert s.get("hx") == "pw"
    run.rc = 1
    assert s.get("hx") is None
    s.clear("hx")
    assert run.calls[-1][0][1] == "clear"


def test_launcher_is_executable():
    assert os.access(ROOT / "bin" / "hx-polkit-agent", os.X_OK)
