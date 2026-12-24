"""scripts/homed_rules.py: audit events -> grouped summary -> suggested rules -> hx-archguard commands"""
import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import homed_rules as hr  # noqa: E402

CLI_LINES = """\
2026-12-25 01:28:34 #115 would-deny symlink .zhistory.LOCK           exe=/usr/bin/zsh comm=zsh pid=639071 uid=1000
2026-12-25 01:28:37 #116 would-deny symlink .zhistory.LOCK           exe=/usr/bin/zsh comm=zsh pid=616021 uid=1000
2026-12-25 01:29:00 #117 would-deny create  .gitconfig.lock          exe=/usr/bin/git comm=git pid=1 uid=1000
2026-12-25 01:29:01 #118 would-deny create  .claude.json.tmp.4242.1766123456789 exe=/home/hx/.local/share/claude/versions/2.1.0 comm=claude pid=2 uid=1000
2026-12-25 01:29:02 #119 would-deny mkdir   my dir                   exe=?foo comm=foo pid=3 uid=1000
2026-12-25 01:29:03 #120 would-deny mknod   zz-hx-archguard-probe    exe=/usr/bin/mknod comm=mknod pid=4 uid=1000
2026-12-25 01:29:04 #121 allowed    create  .viminfz.tmp             exe=/usr/bin/vim comm=vim pid=5 uid=1000
"""

JOURNAL_LINE = (
    "12月 25 01:32:10 loli hx-archguard-homed[412586]: would-deny symlink name=.zhistory.LOCK "
    "exe=/usr/bin/zsh comm=zsh pid=667880 uid=1000"
)


@pytest.mark.parametrize("name,prefix", [
    (".goutputstream-ABC123", ".goutputstream-*"),
    ("foo.lock", "foo.*"),
    ("settings.json.tmp.4f2a9c", "settings.json.*"),
    (".cache-x8Kq2Z", ".cache-*"),
    (".~lock.report.odt#", ".~lock.*"),
    ("notes.txt~", "notes.txt*"),
    (".claude.json.tmp.4242.1766123456789", ".claude.json.*"),
    ("app-2.0", ""),
    (".zhistory.LOCK", ".zhistory.*"),
    ("Downloads", ""),
    (".bashrc", ""),
    (".bash_history", ""),
    (".xsession-errors", ""),
])
def test_prefix_matches_the_agent_card(name, prefix):
    # same table as agent/tests/test_guard_logic.cpp temporary_data
    assert hr.suggest_prefix(name) == prefix


def test_parses_cli_and_journal_lines():
    evs = hr.parse_lines(CLI_LINES.splitlines() + [JOURNAL_LINE, "garbage"])
    assert len(evs) == 8
    assert evs[4].name == "my dir" and evs[4].exe == "?foo"
    assert evs[-1].verdict == "would-deny" and evs[-1].op == "symlink" and evs[-1].exe == "/usr/bin/zsh"


def test_groups_by_program_and_pattern_and_skips_probes():
    groups = hr.group(hr.parse_lines(CLI_LINES.splitlines() + [JOURNAL_LINE]))
    by = {(g.exe, g.pattern): g for g in groups}
    assert by[("/usr/bin/zsh", ".zhistory.*")].count == 3
    assert ("/usr/bin/mknod", "zz-hx-archguard-probe") not in by
    assert groups[0].exe == "/usr/bin/zsh"  # most frequent first


def test_suggest_skips_covered_and_uses_any_exe_for_unknown_or_home_programs():
    evs = hr.parse_lines(CLI_LINES.splitlines())
    known = [{"exe": "/usr/bin/git", "pattern": ".gitconfig.lock", "decision": "allow"}]
    out = hr.suggest(hr.group(evs), known, home="/home/hx")
    rules = {(r["exe"], r["pattern"]) for r in out["rules"]}
    assert ("/usr/bin/git", ".gitconfig.lock") not in rules
    assert ("/usr/bin/vim", ".viminfz.tmp") not in rules  # already allowed
    assert ("*", ".claude.json.*") in rules  # versioned binary under $HOME
    assert ("*", "my dir") in rules
    assert ("/usr/bin/zsh", ".zhistory.*") in rules
    assert all(len(r["id"]) < 16 and r["decision"] == "allow" for r in out["rules"])


def test_summary_hides_home_paths():
    text = hr.summary_markdown(hr.group(hr.parse_lines(CLI_LINES.splitlines())), home="/home/hx")
    assert "/home/hx" not in text
    assert "~/.local/share/claude/versions/2.1.0" in text
    assert "| 2 |" in text


def test_shipped_whitelist_is_valid_and_covers_the_known_writers():
    data = json.loads((ROOT / "data" / "homed-whitelist.json").read_text())
    assert data["version"] == 1
    ids = [r["id"] for r in data["rules"]]
    assert len(ids) == len(set(ids))
    for r in data["rules"]:
        assert hr.valid_rule(r), r
        assert r["decision"] == "allow" and r.get("note")
    covered = [
        ("/usr/bin/zsh", ".zhistory.LOCK"), ("/usr/bin/zsh", ".zsh_history.new"),
        ("/usr/bin/git", ".gitconfig.lock"), ("/usr/bin/kded6", ".gtkrc-2.0.Ab12Cd"),
        ("/opt/claude", ".claude.json.tmp.1.2"), ("/opt/steam", ".steampid"),
        ("/usr/bin/bash", ".bash_history-4242.tmp"),
    ]
    for exe, name in covered:
        assert hr.allowed_by(data["rules"], exe, name), (exe, name)
    assert not hr.allowed_by(data["rules"], "/usr/bin/foo", ".foo")


def test_import_runs_one_command_per_rule_and_skips_missing_programs(tmp_path):
    exe = tmp_path / "tool"
    exe.write_text("")
    rules = [{"id": "a", "exe": "*", "pattern": ".x*", "decision": "allow"},
             {"id": "b", "exe": str(exe), "pattern": ".y", "decision": "deny"},
             {"id": "c", "exe": "/nonexistent/bin", "pattern": ".z", "decision": "allow"}]
    cmds, skipped = hr.import_commands(rules, cli="hx-archguard")
    assert cmds == [["hx-archguard", "allow", "*", ".x*"], ["hx-archguard", "deny", str(exe), ".y"]]
    assert skipped == ["/nonexistent/bin"]
