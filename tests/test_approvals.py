import json
import os
import stat

from conftest import make_req
from hx_polkit_agent import cli
from hx_polkit_agent.approvals import ApprovalStore

PK = "org.freedesktop.policykit.exec"


def test_match_same_program_and_cmdline(tmp_path):
    s = ApprovalStore(tmp_path / "a.json")
    s.add(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --x 1"))
    assert s.find(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --x 1", cookie="other"))
    assert not s.find(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --x 2"))
    assert not s.find(make_req(PK, "/usr/bin/other", "/usr/bin/tool --x 1"))
    assert not s.find(make_req("org.other", "/usr/bin/tool", "/usr/bin/tool --x 1"))


def test_target_user_is_part_of_key(tmp_path):
    s = ApprovalStore(tmp_path / "a.json")
    s.add(make_req(PK, "/usr/bin/tool", "/usr/bin/tool", user="root"))
    assert not s.find(make_req(PK, "/usr/bin/tool", "/usr/bin/tool", user="nobody"))


def test_match_action_only_without_program(tmp_path):
    s = ApprovalStore(tmp_path / "a.json")
    s.add(make_req("org.freedesktop.NetworkManager.wifi.scan"))
    assert s.find(make_req("org.freedesktop.NetworkManager.wifi.scan", cookie="z"))
    assert not s.find(make_req("org.freedesktop.NetworkManager.wifi.share"))


def test_persist_no_plain_cmdline_and_mode(tmp_path):
    p = tmp_path / "cfg" / "a.json"
    s = ApprovalStore(p)
    s.add(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --token SECRET123"))
    text = p.read_text()
    assert "SECRET123" not in text
    assert stat.S_IMODE(os.stat(p).st_mode) == 0o600
    data = json.loads(text)
    assert data["version"] == 1 and len(data["approvals"]) == 1
    assert ApprovalStore(p).find(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --token SECRET123"))


def test_add_is_idempotent_revoke_clear(tmp_path):
    s = ApprovalStore(tmp_path / "a.json")
    a = s.add(make_req("x.a"))
    assert s.add(make_req("x.a")).id == a.id
    s.add(make_req("x.b"))
    assert s.revoke(a.id) and not s.revoke(a.id)
    assert len(s.list()) == 1
    assert s.clear() == 1 and s.list() == []


def test_corrupt_file_is_ignored_not_overwritten(tmp_path):
    p = tmp_path / "a.json"
    p.write_text("{nope")
    s = ApprovalStore(p)
    assert s.list() == []
    assert p.read_text() == "{nope"


def test_touch_updates_usage(tmp_path):
    s = ApprovalStore(tmp_path / "a.json", clock=lambda: 100.0)
    a = s.add(make_req("x.a"))
    s.touch(a)
    assert ApprovalStore(tmp_path / "a.json").list()[0].uses == 1


def test_cli_list_revoke_clear(tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path))
    s = ApprovalStore(tmp_path / "hx-polkit-agent" / "approvals.json")
    a = s.add(make_req("x.a"))
    s.add(make_req("x.b"))
    assert cli.main(["approvals", "list"]) == 0
    out = capsys.readouterr().out
    assert a.id in out and "x.b" in out
    assert cli.main(["approvals", "revoke", a.id]) == 0
    assert cli.main(["approvals", "revoke", "nope"]) == 1
    assert cli.main(["approvals", "clear"]) == 0
    assert "1" in capsys.readouterr().out
    assert cli.main(["approvals", "list"]) == 0
    assert "没有" in capsys.readouterr().out
