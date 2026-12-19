"""polkit 只把 polkit.subject-pid / polkit.caller-pid 交给 agent, 不再带 program / command_line。

这里从 /proc 补全: pkexec 的子命令 (program, command_line, user), 以及发起请求的程序 (caller)。
补全的值只用于显示, 风险判断和记忆授权的匹配键, 不写进日志原文。
"""
from __future__ import annotations

import os
import shlex
import shutil

# pkexec 自己的选项 (pkexec(1)); --user 带参数
_PKEXEC_FLAGS = {"--keep-cwd", "--disable-internal-agent"}


def read_argv(pid: str, proc: str = "/proc") -> list[str]:
    try:
        with open(os.path.join(proc, pid, "cmdline"), "rb") as f:
            raw = f.read()
    except OSError:
        return []
    return [a.decode("utf-8", "surrogateescape") for a in raw.split(b"\0") if a]


def read_exe(pid: str, proc: str = "/proc") -> str:
    try:
        return os.readlink(os.path.join(proc, pid, "exe"))
    except OSError:
        argv = read_argv(pid, proc)
        return argv[0] if argv else ""


def parse_pkexec(argv: list[str]) -> dict[str, str]:
    """argv 形如 [pkexec, --user, root, /usr/bin/foo, a, b] → program/command_line/user。"""
    if not argv or os.path.basename(argv[0]) != "pkexec":
        return {}
    i, user = 1, ""
    while i < len(argv):
        a = argv[i]
        if a == "--user" and i + 1 < len(argv):
            user, i = argv[i + 1], i + 2
        elif a.startswith("--user="):
            user, i = a.split("=", 1)[1], i + 1
        elif a in _PKEXEC_FLAGS:
            i += 1
        elif a == "--":
            i += 1
            break
        else:
            break
    rest = argv[i:]
    if not rest:
        return {}
    prog = rest[0]
    if not os.path.isabs(prog):
        prog = shutil.which(prog) or prog
    return {"program": prog, "command_line": shlex.join([prog, *rest[1:]]), "user": user or "root"}


def enrich(details: dict[str, str], proc: str = "/proc") -> dict[str, str]:
    """返回补全后的 details (不修改入参)。已有 program 时原样返回。"""
    out = dict(details)
    if out.get("program"):
        return out
    subject = out.get("polkit.subject-pid", "")
    caller = out.get("polkit.caller-pid", "")
    for pid in (subject, caller):
        if pid.isdigit():
            pk = parse_pkexec(read_argv(pid, proc))
            if pk:
                out.update(pk)
                return out
    pid = caller if caller.isdigit() else subject
    if pid.isdigit():
        exe = read_exe(pid, proc)
        if exe:
            out["caller"] = exe
    return out
