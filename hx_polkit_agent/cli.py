"""命令行入口: hx-polkit-agent run | approvals | classify | simulate | check | forget-password"""
from __future__ import annotations

import argparse
import os
import shutil
import sys

from .approvals import ApprovalStore, format_table


def _store() -> ApprovalStore:
    from .app import config_dir
    return ApprovalStore(config_dir() / "approvals.json")


def cmd_approvals(a) -> int:
    store = _store()
    if a.op == "list":
        print(format_table(store.list()))
    elif a.op == "revoke":
        if not a.id:
            print("用法: hx-polkit-agent approvals revoke <id>", file=sys.stderr)
            return 2
        if store.revoke(a.id):
            print(f"已撤销 {a.id}")
        else:
            print(f"没有 id 为 {a.id} 的记忆授权", file=sys.stderr)
            return 1
    elif a.op == "clear":
        print(f"已清除 {store.clear()} 条记忆授权")
    return 0


def cmd_classify(a) -> int:
    from .app import config_dir
    from .request import AuthRequest
    from .risk import RiskClassifier, load_rules
    details = {}
    if a.program:
        details["program"] = a.program
        details["command_line"] = a.cmdline or a.program
    req = AuthRequest(a.action, "", "", "cli", details)
    risk = RiskClassifier(load_rules(config_dir() / "rules.toml")).classify(req)
    if risk.high:
        print(f"高风险 [{risk.rule_id}] {risk.title}" + (f" — {risk.reasons[0]}" if risk.reasons else ""))
    else:
        print("普通 (可记住并静默批准)")
    return 0


def cmd_check(_a) -> int:
    ok = True

    def report(name, good, hint=""):
        nonlocal ok
        ok &= bool(good)
        print(f"[{'OK' if good else '缺失'}] {name}" + ("" if good else f"  {hint}"))

    try:
        import gi
        gi.require_version("Polkit", "1.0")
        gi.require_version("PolkitAgent", "1.0")
        from gi.repository import Polkit, PolkitAgent  # noqa: F401
        report("python-gobject + Polkit/PolkitAgent typelib", True)
    except (ImportError, ValueError) as e:
        report("python-gobject + Polkit/PolkitAgent typelib", False, str(e))
    try:
        import PySide6  # noqa: F401
        report("PySide6", True)
    except ImportError as e:
        report("PySide6", False, str(e))
    report("secret-tool", shutil.which("secret-tool"), "pacman -S libsecret")
    helper = "/usr/lib/polkit-1/polkit-agent-helper-1"
    report(helper, os.path.exists(helper))
    report("会话总线 (DBUS_SESSION_BUS_ADDRESS)", os.environ.get("DBUS_SESSION_BUS_ADDRESS"))
    return 0 if ok else 1


def cmd_forget_password(_a) -> int:
    import pwd

    from .secrets_store import SecretToolStore
    SecretToolStore().clear(pwd.getpwuid(os.getuid()).pw_name)
    print("已从 Secret Service 删除保存的授权密码")
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(prog="hx-polkit-agent", description="非模态 polkit 授权代理")
    sub = p.add_subparsers(dest="cmd", required=True)

    r = sub.add_parser("run", help="运行 agent")
    r.add_argument("--dry-run", action="store_true", help="不连接 polkit, 用假请求演示界面 (密码 dryrun)")
    r.add_argument("--script", help="dry-run 时使用的请求 JSON")
    r.add_argument("-v", "--verbose", action="store_true")

    ap = sub.add_parser("approvals", help="管理记忆授权")
    ap.add_argument("op", choices=["list", "revoke", "clear"])
    ap.add_argument("id", nargs="?")

    c = sub.add_parser("classify", help="查看某个请求的风险等级")
    c.add_argument("action")
    c.add_argument("--program")
    c.add_argument("--cmdline")

    s = sub.add_parser("simulate", help="无界面按脚本模拟请求")
    s.add_argument("script")

    sub.add_parser("check", help="检查运行依赖")
    sub.add_parser("forget-password", help="删除保存在 Secret Service 的密码")

    a = p.parse_args(argv)
    if a.cmd == "run":
        from .app import run
        return run(dry_run=a.dry_run, script=a.script, verbose=a.verbose)
    if a.cmd == "approvals":
        return cmd_approvals(a)
    if a.cmd == "classify":
        return cmd_classify(a)
    if a.cmd == "simulate":
        from .app import setup_logging
        from .simulate import main as sim_main
        setup_logging()
        return sim_main(a.script)
    if a.cmd == "check":
        return cmd_check(a)
    if a.cmd == "forget-password":
        return cmd_forget_password(a)
    return 2
