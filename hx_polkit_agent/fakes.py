"""假的 polkit 会话 / 通知 / 卡片 / 定时器, 用于 dry-run 与测试。"""
from __future__ import annotations

import itertools
import logging

log = logging.getLogger(__name__)


class FakeSession:
    """模拟 PolkitAgent.Session: 密码等于 correct 即成功。"""

    created: list["FakeSession"] = []

    def __init__(self, identity, cookie, handlers, correct: str, prompts: int = 1):
        self.identity, self.cookie, self.h = identity, cookie, handlers
        self.correct = correct
        self.prompts_left = prompts
        self.responses: list[str] = []
        self.cancelled = False
        self.done = False
        FakeSession.created.append(self)

    def initiate(self) -> None:
        self.h.request("Password: ", False)

    def response(self, text: str) -> None:
        if self.done or self.cancelled:
            return
        self.responses.append(text)
        if text != self.correct:
            self.done = True
            self.h.show_error("Authentication failure")
            self.h.completed(False)
            return
        self.prompts_left -= 1
        if self.prompts_left > 0:
            self.h.request("Verification code: ", False)
            return
        self.done = True
        self.h.completed(True)

    def cancel(self) -> None:
        self.cancelled = True


def fake_session_factory(correct: str, prompts: int = 1):
    def factory(identity, cookie, handlers):
        return FakeSession(identity, cookie, handlers, correct, prompts)
    return factory


class _Timer:
    def __init__(self, due: float, fn):
        self.due, self.fn, self.cancelled = due, fn, False

    def cancel(self) -> None:
        self.cancelled = True


class ManualScheduler:
    """手动推进时间的定时器。"""

    def __init__(self):
        self.now = 0.0
        self.timers: list[_Timer] = []

    def call_later(self, seconds: float, fn) -> _Timer:
        t = _Timer(self.now + seconds, fn)
        self.timers.append(t)
        return t

    def advance(self, seconds: float) -> None:
        self.now += seconds
        for t in sorted(self.timers, key=lambda t: t.due):
            if not t.cancelled and t.due <= self.now:
                t.cancelled = True
                t.fn()


class RecordingNotifier:
    def __init__(self):
        self._ids = itertools.count(1)
        self.shown: dict[int, object] = {}
        self.closed: list[int] = []
        self.infos: list[tuple[str, str]] = []
        self.history: list[tuple[int, object]] = []

    def show(self, view) -> int:
        nid = next(self._ids)
        self.shown[nid] = view
        self.history.append((nid, view))
        return nid

    def close(self, nid) -> None:
        self.closed.append(nid)
        self.shown.pop(nid, None)

    def info(self, title: str, body: str) -> None:
        self.infos.append((title, body))

    def current(self):
        return next(iter(self.shown.items()), (None, None))


class ScriptedPrompter:
    """记录卡片请求, 由测试/脚本调用 answer() 作答。"""

    def __init__(self):
        self.asks: dict[str, tuple[object, object]] = {}
        self.history: list[tuple[str, object]] = []

    def ask(self, pid, view, callback) -> None:
        self.asks[pid] = (view, callback)
        self.history.append((pid, view))

    def close(self, pid) -> None:
        self.asks.pop(pid, None)

    def answer(self, pid, password, remember=True) -> None:
        _view, cb = self.asks.pop(pid)
        cb(password, remember)


class RecordingTray:
    def __init__(self):
        self.items: list = []

    def update(self, items) -> None:
        self.items = list(items)
