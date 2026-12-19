"""记忆授权: ~/.config/hx-polkit-agent/approvals.json。

只保存 action id、程序路径、命令行的 sha256 与时间; 不保存命令行原文。
"""
from __future__ import annotations

import json
import logging
import os
import secrets
import tempfile
import time
from dataclasses import asdict, dataclass
from pathlib import Path

from .request import AuthRequest

log = logging.getLogger(__name__)
VERSION = 1


@dataclass
class Approval:
    id: str
    action: str
    program: str
    cmdline_sha256: str
    created: float
    last_used: float = 0.0
    uses: int = 0

    def key(self) -> tuple[str, str, str]:
        return (self.action, self.program, self.cmdline_sha256)


class ApprovalStore:
    def __init__(self, path: Path, clock=time.time):
        self.path = path
        self.clock = clock
        self._items: list[Approval] = []
        self.reload()

    # ---------------- 持久化 ----------------
    def reload(self) -> None:
        self._items = []
        try:
            raw = json.loads(self.path.read_text("utf-8"))
        except FileNotFoundError:
            return
        except (OSError, ValueError) as e:
            # 文件损坏: 当作空 (更安全, 只会多问一次), 但不覆盖原文件以便排查
            log.error("记忆授权文件无法读取, 本次忽略: %s", e)
            return
        for item in raw.get("approvals", []):
            try:
                self._items.append(Approval(**item))
            except TypeError:
                log.warning("忽略格式不对的记忆授权条目")

    def save(self) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
        data = {"version": VERSION, "approvals": [asdict(a) for a in self._items]}
        fd, tmp = tempfile.mkstemp(dir=self.path.parent, prefix=".approvals.", suffix=".tmp")
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                os.fchmod(f.fileno(), 0o600)
                json.dump(data, f, ensure_ascii=False, indent=2)
                f.write("\n")
            os.replace(tmp, self.path)
        except BaseException:
            try:
                os.unlink(tmp)
            except OSError:
                pass
            raise

    # ---------------- 查询/修改 ----------------
    def list(self) -> list[Approval]:
        return list(self._items)

    def find(self, req: AuthRequest) -> Approval | None:
        key = req.match_key()
        for a in self._items:
            if a.key() == key:
                return a
        return None

    def add(self, req: AuthRequest) -> Approval:
        existing = self.find(req)
        if existing:
            return existing
        action, program, digest = req.match_key()
        a = Approval(id=secrets.token_hex(4), action=action, program=program,
                     cmdline_sha256=digest, created=self.clock())
        self._items.append(a)
        self.save()
        return a

    def touch(self, approval: Approval) -> None:
        approval.last_used = self.clock()
        approval.uses += 1
        try:
            self.save()
        except OSError as e:
            log.warning("无法更新记忆授权使用时间: %s", e)

    def revoke(self, approval_id: str) -> bool:
        before = len(self._items)
        self._items = [a for a in self._items if a.id != approval_id]
        if len(self._items) != before:
            self.save()
            return True
        return False

    def clear(self) -> int:
        n = len(self._items)
        self._items = []
        self.save()
        return n


def format_table(items: list[Approval]) -> str:
    if not items:
        return "(没有记忆的授权)"
    rows = [("ID", "动作", "程序", "命令行#", "创建", "上次使用", "次数")]
    for a in items:
        rows.append((
            a.id, a.action, a.program or "-", a.cmdline_sha256[:12] or "-",
            _fmt_time(a.created), _fmt_time(a.last_used) if a.last_used else "-", str(a.uses),
        ))
    widths = [max(len(r[i]) for r in rows) for i in range(len(rows[0]))]
    return "\n".join("  ".join(c.ljust(w) for c, w in zip(r, widths)).rstrip() for r in rows)


def _fmt_time(t: float) -> str:
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(t))
