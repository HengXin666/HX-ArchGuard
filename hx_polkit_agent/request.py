"""与 polkit / GI 无关的授权请求模型。"""
from __future__ import annotations

import hashlib
import os
import shlex
from dataclasses import dataclass, field


@dataclass(frozen=True)
class Identity:
    """polkit 身份。kind: "user" | "group" | "netgroup"。"""

    kind: str
    uid: int = -1
    name: str = ""

    def label(self) -> str:
        if self.kind == "user":
            return self.name or f"uid {self.uid}"
        return f"{self.kind}:{self.name}"


@dataclass
class AuthRequest:
    """一次 BeginAuthentication 调用的内容。"""

    action_id: str
    message: str
    icon_name: str
    cookie: str
    details: dict[str, str] = field(default_factory=dict)
    identities: list[Identity] = field(default_factory=list)

    # ---- pkexec 等带有程序信息的请求 ----
    @property
    def program(self) -> str:
        return self.details.get("program", "")

    @property
    def command_line(self) -> str:
        return self.details.get("command_line", "")

    @property
    def target_user(self) -> str:
        return self.details.get("user", "")

    def argv(self) -> list[str]:
        """解析 command_line；解析失败时退回空白切分。"""
        cmd = self.command_line
        if not cmd:
            return [self.program] if self.program else []
        try:
            return shlex.split(cmd)
        except ValueError:
            return cmd.split()

    def match_key(self) -> tuple[str, str, str]:
        """记忆授权的匹配键: (action, program, cmdline 哈希)。

        无程序的动作只按 action id 匹配。哈希里带上 pkexec 的目标用户，
        避免 `pkexec --user a` 与 `--user b` 共用一条记忆。
        """
        if not self.program:
            # 非 pkexec 动作: 按 action + 发起程序匹配 (同一个程序的同一种请求)
            return (self.action_id, self.details.get("caller", ""), "")
        return (self.action_id, self.program, cmdline_hash(self.command_line, self.target_user))

    def short_id(self) -> str:
        return hashlib.sha256(self.cookie.encode()).hexdigest()[:8]

    def log_repr(self) -> str:
        """可以写进日志的描述: 不含命令行原文（可能带口令等参数）。"""
        prog = os.path.basename(self.program) if self.program else "-"
        h = cmdline_hash(self.command_line, self.target_user)[:12] if self.command_line else "-"
        return f"req={self.short_id()} action={self.action_id} program={prog} cmd#={h}"


def cmdline_hash(cmdline: str, target_user: str = "") -> str:
    data = cmdline.encode("utf-8", "surrogateescape") + b"\0user=" + target_user.encode()
    return hashlib.sha256(data).hexdigest()


def pick_identity(identities: list[Identity], my_uid: int) -> Identity | None:
    """优先选当前用户; 否则第一个 unix 用户 (例如 root)。"""
    users = [i for i in identities if i.kind == "user"]
    for ident in users:
        if ident.uid == my_uid:
            return ident
    return users[0] if users else None
