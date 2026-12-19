"""核心决策逻辑, 不依赖 GI / Qt, 便于测试。

依赖 (都可以用假的替换):
  notifier   show(view) -> handle; close(handle); info(title, body)
  prompter   ask(pid, view, callback(password|None, remember)); close(pid)
  tray       update(list[PendingView])
  scheduler  call_later(seconds, fn) -> 有 cancel() 的对象
  session_factory(identity, cookie, handlers) -> 有 initiate()/response(str)/cancel() 的对象
  secrets    get/store/clear(user)
  approvals  ApprovalStore
"""
from __future__ import annotations

import html
import logging
import os
from dataclasses import dataclass, field
from typing import Callable

from .request import AuthRequest, Identity, pick_identity
from .risk import Risk, RiskClassifier

log = logging.getLogger(__name__)

TIMEOUT_SECONDS = 300
MAX_CARD_ATTEMPTS = 3

ALLOW, DENY, ALWAYS, RENOTIFY = "allow", "deny", "always", "renotify"
LABELS = {ALLOW: "允许", DENY: "拒绝", ALWAYS: "总是允许"}

# 结果
AUTHORIZED, FAILED, DENIED, TIMEOUT, CANCELLED = "authorized", "failed", "denied", "timeout", "cancelled"


@dataclass
class NotifyView:
    title: str
    body: str
    icon: str
    actions: list[tuple[str, str]]
    high: bool


@dataclass
class PromptView:
    title: str
    message: str
    identity: str
    prompt: str = "密码:"
    error: str = ""
    echo: bool = False
    can_remember: bool = True
    high: bool = False


@dataclass
class PendingView:
    id: str
    title: str
    high: bool
    can_always: bool


@dataclass
class SessionHandlers:
    request: Callable[[str, bool], None]
    show_error: Callable[[str], None]
    show_info: Callable[[str], None]
    completed: Callable[[bool], None]


@dataclass
class Pending:
    req: AuthRequest
    risk: Risk
    ident: Identity | None
    done: Callable[[str], None]
    notif: object = None
    timer: object = None
    session: object = None
    remember: bool = False
    source: str = ""          # "stored" | "card"
    password: str | None = None   # 本次会话要提交的密码, 结束时清空
    answered: bool = False
    store_password: bool = False
    attempts: int = 0
    errors: list[str] = field(default_factory=list)
    silent: bool = False
    finished: bool = False

    @property
    def id(self) -> str:
        return self.req.short_id()


class Controller:
    def __init__(self, *, classifier: RiskClassifier, approvals, secrets, notifier, prompter,
                 tray, scheduler, session_factory, my_uid: int | None = None, my_name: str | None = None,
                 timeout: float = TIMEOUT_SECONDS):
        self.classifier = classifier
        self.approvals = approvals
        self.secrets = secrets
        self.notifier = notifier
        self.prompter = prompter
        self.tray = tray
        self.scheduler = scheduler
        self.session_factory = session_factory
        self.my_uid = os.getuid() if my_uid is None else my_uid
        self.my_name = my_name or _user_name(self.my_uid)
        self.timeout = timeout
        self.pending: dict[str, Pending] = {}

    # ================= 来自 polkit =================
    def begin(self, req: AuthRequest, done: Callable[[str], None]) -> None:
        risk = self.classifier.classify(req)
        ident = pick_identity(req.identities, self.my_uid)
        p = Pending(req=req, risk=risk, ident=ident, done=done)
        self.pending[p.id] = p
        log.info("收到请求 %s risk=%s ident=%s", req.log_repr(), risk.rule_id or "normal",
                 ident.label() if ident else "-")
        if ident is None:
            log.warning("请求 %s 没有可用的 unix 用户身份", p.id)
            self._finish(p, FAILED)
            return
        p.timer = self.scheduler.call_later(self.timeout, lambda: self._on_timeout(p.id))

        if not risk.high and self._is_self(ident):
            self.approvals.reload()
            approval = self.approvals.find(req)
            stored = self.secrets.get(ident.name) if approval else None
            if approval and stored:
                log.info("请求 %s 与记忆授权 %s 相同, 静默批准", p.id, approval.id)
                self.approvals.touch(approval)
                p.silent = True
                self._start_session(p, stored, "stored")
                return
        self._show_notification(p)

    def cancel(self, cookie: str) -> None:
        """polkit 取消了请求 (例如 pkexec 被 Ctrl+C)。"""
        for p in list(self.pending.values()):
            if p.req.cookie == cookie:
                log.info("请求 %s 被 polkit 取消", p.id)
                self._finish(p, CANCELLED)

    # ================= 用户操作 =================
    def on_action(self, pid: str, key: str) -> None:
        p = self.pending.get(pid)
        if p is None or p.finished:
            return
        if key == DENY:
            log.info("用户拒绝请求 %s", pid)
            self._finish(p, DENIED)
        elif key in (ALLOW, ALWAYS):
            if p.session is not None:
                return  # 正在认证, 忽略重复点击
            p.remember = key == ALWAYS and not p.risk.high
            log.info("用户%s请求 %s", "总是允许" if p.remember else "允许", pid)
            self._proceed(p)
        elif key == RENOTIFY:
            self._show_notification(p)

    def on_notification_action(self, handle, key: str) -> None:
        for p in self.pending.values():
            if p.notif is not None and p.notif == handle:
                self.on_action(p.id, key)
                return

    def on_notification_closed(self, handle) -> None:
        for p in self.pending.values():
            if p.notif is not None and p.notif == handle:
                p.notif = None  # 仍然挂在托盘里

    # ================= 内部 =================
    def _is_self(self, ident: Identity | None) -> bool:
        return ident is not None and ident.kind == "user" and ident.uid == self.my_uid

    def _proceed(self, p: Pending) -> None:
        stored = self.secrets.get(p.ident.name) if self._is_self(p.ident) else None
        if stored:
            self._start_session(p, stored, "stored")
        else:
            self._ask_password(p, "")

    def _ask_password(self, p: Pending, error: str, prompt: str = "密码:", echo: bool = False) -> None:
        view = PromptView(
            title=_title(p), message=p.req.message, identity=p.ident.label() if p.ident else "?",
            prompt=prompt, error=error, echo=echo, can_remember=self._is_self(p.ident), high=p.risk.high,
        )
        self.prompter.ask(p.id, view, lambda pw, remember: self._on_card(p.id, pw, remember))

    def _on_card(self, pid: str, password: str | None, remember: bool) -> None:
        p = self.pending.get(pid)
        if p is None or p.finished:
            return
        if password is None:
            log.info("用户在密码卡片上取消请求 %s", pid)
            self._finish(p, DENIED)
            return
        p.store_password = remember and self._is_self(p.ident)
        self._start_session(p, password, "card")

    def _start_session(self, p: Pending, password: str, source: str) -> None:
        p.source = source
        p.password = password
        p.answered = False
        p.errors = []
        handlers = SessionHandlers(
            request=lambda prompt, echo: self._on_session_request(p.id, prompt, echo),
            show_error=lambda text: self._on_session_error(p.id, text),
            show_info=lambda _text: log.info("请求 %s: 收到 PAM 信息提示 (内容不记录)", p.id),
            completed=lambda gained: self._on_session_completed(p.id, gained),
        )
        p.session = self.session_factory(p.ident, p.req.cookie, handlers)
        p.session.initiate()

    def _on_session_request(self, pid: str, prompt: str, echo: bool) -> None:
        p = self.pending.get(pid)
        if p is None or p.session is None:
            return
        if not p.answered and not echo and p.password is not None:
            p.answered = True
            p.session.response(p.password)
            return
        # 第二次提问 (例如 OTP) 或需要回显的提问: 交给卡片
        session = p.session
        def answer(pw, _remember):
            if pw is None:
                self._finish(p, DENIED)
            else:
                session.response(pw)
        view = PromptView(title=_title(p), message=p.req.message, identity=p.ident.label(),
                          prompt=prompt, echo=echo, can_remember=False, high=p.risk.high)
        self.prompter.ask(p.id, view, answer)

    def _on_session_error(self, pid: str, text: str) -> None:
        p = self.pending.get(pid)
        if p is not None:
            p.errors.append(text)
            log.info("请求 %s: 认证错误提示 (已隐藏内容)", pid)

    def _on_session_completed(self, pid: str, gained: bool) -> None:
        p = self.pending.get(pid)
        if p is None or p.finished:
            return
        p.session = None  # 会话已结束, 无需 cancel
        if gained:
            if p.remember and not p.risk.high:
                self.approvals.reload()
                a = self.approvals.add(p.req)
                log.info("已记忆授权 %s (%s)", a.id, p.req.action_id)
            self._finish(p, AUTHORIZED)
            return
        # 失败
        if p.source == "stored":
            log.warning("已保存的密码被拒绝, 删除并改为询问 (请求 %s)", pid)
            self.secrets.clear(p.ident.name)
            if p.notif is not None:
                self.notifier.close(p.notif)
                p.notif = None
            self._ask_password(p, "已保存的密码无效 (可能已修改), 请重新输入")
            return
        p.attempts += 1
        if p.attempts >= MAX_CARD_ATTEMPTS:
            log.warning("请求 %s 连续 %d 次密码错误, 放弃", pid, p.attempts)
            self._finish(p, FAILED)
            return
        self._ask_password(p, "密码错误, 请重试")

    def _show_notification(self, p: Pending) -> None:
        if p.notif is not None:
            self.notifier.close(p.notif)
        actions = [(ALLOW, LABELS[ALLOW]), (DENY, LABELS[DENY])]
        if not p.risk.high:
            actions.append((ALWAYS, LABELS[ALWAYS]))
        view = NotifyView(title=_title(p), body=_body(p), icon=p.req.icon_name or "dialog-password",
                          actions=actions, high=p.risk.high)
        p.notif = self.notifier.show(view)
        self._update_tray()

    def _on_timeout(self, pid: str) -> None:
        p = self.pending.get(pid)
        if p is None or p.finished:
            return
        log.info("请求 %s 5 分钟无人处理, 已取消", pid)
        p.timer = None
        self._finish(p, TIMEOUT)
        self.notifier.info("授权请求已超时取消", _plain(p.req.message))

    def _finish(self, p: Pending, result: str) -> None:
        if p.finished:
            return
        p.finished = True
        self.pending.pop(p.id, None)
        if p.timer is not None:
            p.timer.cancel()
        if p.session is not None:
            _safe_cancel(p.session)
            p.session = None
        if p.notif is not None:
            self.notifier.close(p.notif)
            p.notif = None
        self.prompter.close(p.id)
        if result == AUTHORIZED and p.source == "card" and p.store_password and p.password:
            self.secrets.store(p.ident.name, p.password)
        p.password = None
        log.info("请求 %s 结束: %s%s", p.id, result, " (静默)" if p.silent else "")
        self._update_tray()
        p.done(result)

    def _update_tray(self) -> None:
        self.tray.update([PendingView(p.id, _plain(p.req.message) or p.req.action_id, p.risk.high,
                                      not p.risk.high) for p in self.pending.values()])


def _safe_cancel(session) -> None:
    try:
        session.cancel()
    except Exception:  # noqa: BLE001 - 会话可能已结束
        pass


def _title(p: Pending) -> str:
    return ("⚠ 高风险操作需要授权" if p.risk.high else "需要授权")


def _plain(text: str) -> str:
    return " ".join((text or "").split())


def _body(p: Pending) -> str:
    e = html.escape
    lines = [e(_plain(p.req.message) or p.req.action_id)]
    if p.req.program:
        cmd = _plain(p.req.command_line) or p.req.program
        lines.append("命令: " + e(cmd[:160] + ("…" if len(cmd) > 160 else "")))
    lines.append("动作: " + e(p.req.action_id))
    if p.ident:
        lines.append("身份: " + e(p.ident.label()))
    if p.risk.high:
        lines.append("<b>高风险: " + e(p.risk.title) + "</b>" + (" — " + e(p.risk.reasons[0]) if p.risk.reasons else ""))
    return "\n".join(lines)


def _user_name(uid: int) -> str:
    try:
        import pwd
        return pwd.getpwuid(uid).pw_name
    except (KeyError, ImportError):
        return str(uid)
