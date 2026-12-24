#!/usr/bin/env python3
"""Home-guard audit events -> per program + name pattern summary -> suggested rules -> hx-archguard commands

  homed_rules.py summary [FILE...]          markdown table; no FILE reads the daemon over D-Bus
  homed_rules.py suggest [FILE...] [--known RULES.json]...   rules.json on stdout
  homed_rules.py import RULES.json [--dry-run]               hx-archguard allow/deny per rule

FILE is `hx-archguard events -n 2000` or `journalctl -u hx-archguard-homed` output; - is stdin
"""
import argparse
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
from dataclasses import dataclass, field

PREFIX_MAX = 32
EXACT_MAX = 64
# names the install script and the selftest create on purpose
PROBES = re.compile(r"^zz-h(x-archguard|g)-")

TEMP_WORD = re.compile(r"^(tmp|temp|lock|lck|swp|swx|part|partial|new|bak|old|crdownload)$", re.I)
SEPS = ".-_~#"

# hx-archguard events: "<date> <time> #<id> <verdict> <op> <name> exe=..."
CLI_RE = re.compile(r"^\S+ \S+ #\d+ (?P<verdict>\S+)\s+(?P<op>\S+)\s+(?P<name>.*?)\s+exe=(?P<exe>\S+) comm=(?P<comm>\S*)")
# journal: "... hx-archguard-homed[pid]: <verdict> <op> name=<name> exe=..."
JOURNAL_RE = re.compile(r"hx-archguard-homed\[\d+\]: (?P<verdict>allowed|would-deny|denied) (?P<op>\S+) "
                        r"name=(?P<name>.*?) exe=(?P<exe>\S+) comm=(?P<comm>\S*)")


@dataclass
class Event:
    verdict: str
    op: str
    name: str
    exe: str
    comm: str = ""


@dataclass
class Group:
    exe: str
    pattern: str
    count: int = 0
    ops: set = field(default_factory=set)
    verdicts: set = field(default_factory=set)
    names: set = field(default_factory=set)


def _random_token(t):
    if re.fullmatch(r"[0-9]{3,}", t):
        return True
    if len(t) < 6 or not re.fullmatch(r"[A-Za-z0-9]+", t):
        return False
    digit = any(c.isdigit() for c in t)
    letter = any(c.isalpha() for c in t)
    return (digit and letter) or bool(re.fullmatch(r"[0-9a-fA-F]+", t))


def _volatile_tail(name):
    """Index of the separator before the temp words and random tokens at the end; -1 if none"""
    end, cut = len(name), -1
    while end > 0:
        start = end
        while start > 0 and name[start - 1] not in SEPS:
            start -= 1
        token = name[start:end]
        if start == 0 or not (TEMP_WORD.match(token) or _random_token(token)):
            break
        cut = start - 1
        end = start - 1
        while end > 0 and name[end - 1] in SEPS:
            end -= 1
    return cut


def _truncate_utf8(s, limit):
    out, used = "", 0
    for ch in s:
        n = len(ch.encode())
        if used + n > limit:
            break
        out += ch
        used += n
    return out


def looks_temporary(name):
    if name.endswith("~") or (name.startswith("#") and name.endswith("#")):
        return True
    if name.startswith(".~lock.") or name.startswith(".goutputstream-"):
        return True
    return _volatile_tail(name) > 0


def suggest_prefix(name):
    """Same answer as the agent card's suggestPrefix: "stem*" for temp-looking names, else empty"""
    if not looks_temporary(name):
        return ""
    if name.startswith(".~lock."):
        stem = ".~lock."
    elif name.startswith(".goutputstream-"):
        stem = ".goutputstream-"
    elif (cut := _volatile_tail(name)) > 0:
        stem = name[:cut + 1]
    elif name.endswith("~"):
        stem = name[:-1]
    else:
        stem = ""
    stem = _truncate_utf8(stem, PREFIX_MAX)
    if len(stem) < 2 or stem == "." or stem == name:
        return ""
    return stem + "*"


def parse_lines(lines):
    out = []
    for line in lines:
        m = CLI_RE.match(line) or JOURNAL_RE.search(line)
        if m:
            out.append(Event(m["verdict"], m["op"], m["name"], m["exe"], m["comm"]))
    return out


def events_from_bus(limit=2000):
    cmd = ["busctl", "--system", "--json=short", "call", "org.hx.ArchGuard1", "/org/hx/ArchGuard1",
           "org.hx.ArchGuard1.Home", "RecentEvents", "u", str(limit)]
    data = json.loads(subprocess.run(cmd, check=True, capture_output=True, text=True).stdout)
    # (t id, s op, s name, u pid, u uid, s exe, s comm, s verdict, t time_usec)
    return [Event(e[7], e[1], e[2], e[5], e[6]) for e in data["data"][0]]


def pattern_matches(pattern, name):
    if pattern == "*":
        return True
    if pattern.endswith("*"):
        return name.startswith(pattern[:-1])
    return pattern == name


def allowed_by(rules, exe, name):
    """Daemon semantics: any deny wins, then any allow"""
    hits = [r["decision"] for r in rules if r["exe"] in ("*", exe) and pattern_matches(r["pattern"], name)]
    return "deny" not in hits and "allow" in hits


def valid_rule(r):
    exe, pat = r.get("exe", ""), r.get("pattern", "")
    if r.get("decision") not in ("allow", "deny") or not r.get("id") or len(r["id"]) >= 16:
        return False
    if exe != "*" and not exe.startswith("/"):
        return False
    if not pat or "/" in pat or pat in (".", ".."):
        return False
    if pat == "*":
        return True
    if "*" in pat:
        return pat.index("*") == len(pat) - 1 and 1 <= len(pat[:-1].encode()) <= PREFIX_MAX
    return len(pat.encode()) < EXACT_MAX


def group(events):
    groups = {}
    for e in events:
        if PROBES.match(e.name):
            continue
        pattern = suggest_prefix(e.name) or e.name
        g = groups.setdefault((e.exe, pattern), Group(e.exe, pattern))
        g.count += 1
        g.ops.add(e.op)
        g.verdicts.add(e.verdict)
        g.names.add(e.name)
    return sorted(groups.values(), key=lambda g: (-g.count, g.exe, g.pattern))


def _rule_exe(exe, home):
    # unknown binaries (?name) and binaries under $HOME (versioned installs) cannot be pinned by path
    if exe.startswith("?") or (home and exe.startswith(home.rstrip("/") + "/")):
        return "*"
    return exe


def _rule_id(exe, pattern):
    return hashlib.sha256(f"{exe}\n{pattern}".encode()).hexdigest()[:8]


def suggest(groups, known=(), home=None):
    known = list(known)
    rules = []
    for g in groups:
        if g.verdicts == {"allowed"}:
            continue
        exe = _rule_exe(g.exe, home)
        if all(allowed_by(known + rules, g.exe, n) for n in g.names):
            continue
        rule = {"id": _rule_id(exe, g.pattern), "exe": exe, "pattern": g.pattern, "decision": "allow",
                "note": f"{g.count} events: {', '.join(sorted(g.ops))}"}
        if valid_rule(rule):
            rules.append(rule)
    return {"version": 1, "rules": rules}


def _redact(path, home):
    if home and path.startswith(home.rstrip("/") + "/"):
        return "~/" + path[len(home.rstrip("/")) + 1:]
    return path


def summary_markdown(groups, home=None):
    lines = ["| 次数 | 程序 | 名字模式 | 操作 | 结果 |", "|---:|---|---|---|---|"]
    for g in groups:
        lines.append(f"| {g.count} | `{_redact(g.exe, home)}` | `{g.pattern}` | {', '.join(sorted(g.ops))} | "
                     f"{', '.join(sorted(g.verdicts))} |")
    total = sum(g.count for g in groups)
    lines.append("")
    lines.append(f"共 {total} 条, {len(groups)} 组")
    return "\n".join(lines)


def import_commands(rules, cli="hx-archguard"):
    cmds, skipped = [], []
    for r in rules:
        if r["exe"] != "*" and not os.path.exists(r["exe"]):
            skipped.append(r["exe"])
            continue
        cmds.append([cli, r["decision"], r["exe"], r["pattern"]])
    return cmds, skipped


def _load_events(files):
    if not files:
        return events_from_bus()
    lines = []
    for f in files:
        with (sys.stdin if f == "-" else open(f, encoding="utf-8", errors="replace")) as fh:
            lines += fh.read().splitlines()
    return parse_lines(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("summary")
    s.add_argument("files", nargs="*")
    g = sub.add_parser("suggest")
    g.add_argument("files", nargs="*")
    g.add_argument("--known", action="append", default=[], help="rules.json whose rules count as present")
    i = sub.add_parser("import")
    i.add_argument("rules")
    i.add_argument("--dry-run", action="store_true")
    i.add_argument("--cli", default="hx-archguard")
    a = ap.parse_args(argv)
    home = os.path.expanduser("~")

    if a.cmd == "summary":
        print(summary_markdown(group(_load_events(a.files)), home))
    elif a.cmd == "suggest":
        known = []
        for k in a.known:
            with open(k, encoding="utf-8") as fh:
                known += json.load(fh)["rules"]
        print(json.dumps(suggest(group(_load_events(a.files)), known, home), ensure_ascii=False, indent=2))
    else:
        with open(a.rules, encoding="utf-8") as fh:
            rules = json.load(fh)["rules"]
        cmds, skipped = import_commands(rules, a.cli)
        for exe in skipped:
            print(f"skip (not installed): {exe}", file=sys.stderr)
        for c in cmds:
            if a.dry_run:
                print(shlex.join(c))
                continue
            print("+", shlex.join(c), file=sys.stderr)
            subprocess.run(c, check=True, stdout=subprocess.DEVNULL)
    return 0


if __name__ == "__main__":
    sys.exit(main())
