"""无界面模拟: 不需要 polkit / Qt, 按脚本喂请求并打印每一步的决定。

脚本格式 (JSON):
{
  "password": "正确密码",              # 假会话接受的密码
  "stored_password": "已保存的密码",     # 可选, 模拟 Secret Service 里已有的密码
  "steps": [
    {"request": {"action_id": "...", "message": "...", "program": "...", "command_line": "...",
                 "identity_uid": 1000},
     "do": ["allow" | "always" | "deny" | "card:<密码>" | "card-noremember:<密码>" | "card-cancel"
            | "wait:<秒>" | "polkit-cancel"]}
  ]
}
"""
from __future__ import annotations

import json
import os
import tempfile
from pathlib import Path

from .approvals import ApprovalStore
from .controller import Controller
from .fakes import ManualScheduler, RecordingNotifier, RecordingTray, ScriptedPrompter, fake_session_factory
from .request import AuthRequest, Identity
from .risk import RiskClassifier, load_rules
from .secrets_store import MemorySecretStore


def build_request(spec: dict, n: int, my_uid: int, my_name: str) -> AuthRequest:
    details = {}
    for key in ("program", "command_line", "user"):
        if spec.get(key):
            details[key] = spec[key]
    uid = spec.get("identity_uid", my_uid)
    name = my_name if uid == my_uid else spec.get("identity_name", "root" if uid == 0 else str(uid))
    return AuthRequest(
        action_id=spec["action_id"], message=spec.get("message", spec["action_id"]),
        icon_name=spec.get("icon", ""), cookie=f"sim-cookie-{n}", details=details,
        identities=[Identity("user", uid, name)],
    )


def run_script(script: dict, approvals_path: Path | None = None, out=print, home: str | None = None) -> list[str]:
    my_uid, my_name = os.getuid(), "hx"
    tmp = None
    if approvals_path is None:
        tmp = tempfile.TemporaryDirectory()
        approvals_path = Path(tmp.name) / "approvals.json"
    sched = ManualScheduler()
    notifier, prompter, tray = RecordingNotifier(), ScriptedPrompter(), RecordingTray()
    secrets = MemorySecretStore({my_name: script["stored_password"]} if script.get("stored_password") else {})
    ctl = Controller(
        classifier=RiskClassifier(load_rules(), home=home), approvals=ApprovalStore(approvals_path),
        secrets=secrets, notifier=notifier, prompter=prompter, tray=tray, scheduler=sched,
        session_factory=fake_session_factory(script.get("password", "dryrun")),
        my_uid=my_uid, my_name=my_name,
    )
    results: list[str] = []
    for n, step in enumerate(script.get("steps", []), 1):
        req = build_request(step["request"], n, my_uid, my_name)
        outcome: list[str] = []
        seen = (len(notifier.history), len(prompter.history))
        ctl.begin(req, outcome.append)
        pid = req.short_id()
        if not outcome:
            view = notifier.history[-1][1] if len(notifier.history) > seen[0] else None
            if view is not None:
                out(f"[{n}] 通知: {view.title} | 按钮: {', '.join(l for _, l in view.actions)}")
            elif pid in prompter.asks:
                out(f"[{n}] 密码卡片: {prompter.asks[pid][0].error or '请输入密码'}")
        for act in step.get("do", []):
            if outcome:
                break
            _apply(act, ctl, sched, prompter, req, pid, out, n)
        result = outcome[0] if outcome else "pending"
        out(f"[{n}] {req.action_id} -> {result}" + (" (静默)" if result == "authorized" and seen == (len(notifier.history), len(prompter.history)) else ""))
        results.append(result)
    out(f"记忆授权: {len(ApprovalStore(approvals_path).list())} 条; 已保存密码: {'是' if secrets.data else '否'}")
    if tmp:
        tmp.cleanup()
    return results


def _apply(act, ctl, sched, prompter, req, pid, out, n):
    if act in ("allow", "always", "deny"):
        ctl.on_action(pid, act)
    elif act.startswith("card:") or act.startswith("card-noremember:"):
        if pid not in prompter.asks:
            out(f"[{n}] (没有弹出密码卡片, 忽略 {act.split(':')[0]})")
            return
        prompter.answer(pid, act.split(":", 1)[1], remember=act.startswith("card:"))
        if pid in prompter.asks:
            out(f"[{n}] 密码卡片: {prompter.asks[pid][0].error}")
    elif act == "card-cancel":
        if pid in prompter.asks:
            prompter.answer(pid, None)
    elif act.startswith("wait:"):
        sched.advance(float(act.split(":", 1)[1]))
    elif act == "polkit-cancel":
        ctl.cancel(req.cookie)
    else:
        raise ValueError(f"未知动作: {act}")


def main(path: str) -> int:
    script = json.loads(Path(path).read_text("utf-8"))
    run_script(script)
    return 0
