"""密码保存在 Secret Service (KWallet 提供) 中, 通过 secret-tool。

密码只经过子进程的 stdin/stdout, 不出现在命令行参数、文件或日志里。
"""
from __future__ import annotations

import logging
import shutil
import subprocess

log = logging.getLogger(__name__)

APP_ATTR = "hx-polkit-agent"
TIMEOUT = 20  # KWallet 首次解锁可能要等用户


class SecretToolStore:
    def __init__(self, tool: str | None = None, runner=subprocess.run):
        self.tool = tool or shutil.which("secret-tool") or "secret-tool"
        self.run = runner

    def _attrs(self, user: str) -> list[str]:
        return ["application", APP_ATTR, "kind", "login-password", "user", user]

    def get(self, user: str) -> str | None:
        try:
            p = self.run([self.tool, "lookup", *self._attrs(user)], capture_output=True,
                         timeout=TIMEOUT, check=False)
        except (OSError, subprocess.TimeoutExpired) as e:
            log.warning("读取 Secret Service 失败: %s", type(e).__name__)
            return None
        if p.returncode != 0 or not p.stdout:
            return None
        return p.stdout.decode("utf-8", "surrogateescape")

    def store(self, user: str, password: str) -> bool:
        label = f"hx-polkit-agent: {user} 的系统授权密码"
        try:
            p = self.run([self.tool, "store", f"--label={label}", *self._attrs(user)],
                         input=password.encode("utf-8", "surrogateescape"),
                         capture_output=True, timeout=TIMEOUT, check=False)
        except (OSError, subprocess.TimeoutExpired) as e:
            log.warning("写入 Secret Service 失败: %s", type(e).__name__)
            return False
        if p.returncode != 0:
            log.warning("写入 Secret Service 失败, 退出码 %s", p.returncode)
            return False
        log.info("已在 Secret Service 保存 %s 的授权密码", user)
        return True

    def clear(self, user: str) -> None:
        try:
            self.run([self.tool, "clear", *self._attrs(user)], capture_output=True,
                     timeout=TIMEOUT, check=False)
            log.info("已从 Secret Service 删除 %s 的授权密码", user)
        except (OSError, subprocess.TimeoutExpired) as e:
            log.warning("删除 Secret Service 密码失败: %s", type(e).__name__)


class MemorySecretStore:
    """dry-run 与测试用, 不碰钥匙环。"""

    def __init__(self, initial: dict[str, str] | None = None):
        self.data = dict(initial or {})

    def get(self, user: str) -> str | None:
        return self.data.get(user)

    def store(self, user: str, password: str) -> bool:
        self.data[user] = password
        return True

    def clear(self, user: str) -> None:
        self.data.pop(user, None)
