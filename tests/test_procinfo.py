import os
from hx_polkit_agent.procinfo import enrich, parse_pkexec


def _proc(tmp_path, pid, argv):
    d = tmp_path / str(pid)
    d.mkdir()
    (d / "cmdline").write_bytes(b"\0".join(a.encode() for a in argv) + b"\0")


def test_parse_pkexec_user_and_args():
    r = parse_pkexec(["/usr/bin/pkexec", "--user", "alice", "/usr/bin/true", "x y"])
    assert r == {"program": "/usr/bin/true", "command_line": "/usr/bin/true 'x y'", "user": "alice"}


def test_parse_pkexec_default_root_and_flags():
    r = parse_pkexec(["pkexec", "--disable-internal-agent", "/usr/bin/setcap", "cap=ep", "/f"])
    assert r["user"] == "root" and r["program"] == "/usr/bin/setcap"


def test_not_pkexec():
    assert parse_pkexec(["/usr/bin/systemctl", "start", "x"]) == {}


def test_enrich_from_subject(tmp_path):
    _proc(tmp_path, 42, ["pkexec", "/usr/bin/true"])
    d = enrich({"polkit.subject-pid": "42", "polkit.caller-pid": "42"}, proc=str(tmp_path))
    assert d["program"] == "/usr/bin/true" and d["user"] == "root"


def test_enrich_caller_for_other_actions(tmp_path):
    _proc(tmp_path, 7, ["/usr/bin/plasma-discover"])
    d = enrich({"polkit.subject-pid": "7", "polkit.caller-pid": "7"}, proc=str(tmp_path))
    assert "program" not in d and d["caller"] == "/usr/bin/plasma-discover"


def test_keeps_existing_program():
    assert enrich({"program": "/x"})["program"] == "/x"
