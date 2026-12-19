"""PySide6 界面: 托盘 + 屏幕角落的非模态密码卡片。

卡片是普通的小顶层窗口: 不设模态、不变暗、不全局抓键盘。
"""
from __future__ import annotations

import logging

from PySide6.QtCore import Qt, QTimer
from PySide6.QtGui import QAction, QCursor, QGuiApplication, QIcon
from PySide6.QtWidgets import (QCheckBox, QHBoxLayout, QLabel, QLineEdit, QMenu, QPushButton,
                               QSystemTrayIcon, QVBoxLayout, QWidget)

from .controller import ALLOW, ALWAYS, DENY, RENOTIFY

log = logging.getLogger(__name__)
MARGIN = 16


class _Timer:
    def __init__(self, owner: set, seconds: float, fn):
        self.owner = owner
        self.t = QTimer()
        self.t.setSingleShot(True)
        self.t.timeout.connect(lambda: (self.owner.discard(self), fn()))
        self.t.start(int(seconds * 1000))
        owner.add(self)  # 持有引用, 否则 QTimer 会被回收

    def cancel(self) -> None:
        self.t.stop()
        self.owner.discard(self)


class QtScheduler:
    def __init__(self):
        self.live: set[_Timer] = set()

    def call_later(self, seconds: float, fn) -> _Timer:
        return _Timer(self.live, seconds, fn)


class PasswordCard(QWidget):
    def __init__(self, view, on_submit, on_deny, on_later):
        super().__init__(None, Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint)
        self.setObjectName("card")
        self.setAttribute(Qt.WA_DeleteOnClose)
        self.setAttribute(Qt.WA_StyledBackground)
        self.setWindowTitle("hx-polkit-agent")
        self.setWindowModality(Qt.NonModal)
        self.setFixedWidth(380)
        self.on_submit, self.on_deny, self.on_later = on_submit, on_deny, on_later
        accent = "#d9534f" if view.high else "#3daee9"
        self.setStyleSheet(f"""
            #card {{ background: palette(window); border: 1px solid {accent}; border-radius: 10px; }}
            QLabel#title {{ font-weight: 600; color: {accent}; }}
            QLabel#err {{ color: #d9534f; }}
        """)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(14, 12, 14, 12)
        title = QLabel(view.title, objectName="title")
        msg = QLabel(view.message)
        msg.setTextFormat(Qt.PlainText)
        msg.setWordWrap(True)
        who = QLabel(f"身份: {view.identity}")
        who.setStyleSheet("color: palette(mid);")
        self.err = QLabel(view.error, objectName="err")
        self.err.setVisible(bool(view.error))
        self.edit = QLineEdit()
        self.edit.setPlaceholderText(view.prompt.rstrip(": ：") or "密码")
        self.edit.setEchoMode(QLineEdit.Normal if view.echo else QLineEdit.Password)
        self.edit.returnPressed.connect(self._submit)
        self.remember = QCheckBox("记住密码 (保存在 KWallet)")
        self.remember.setChecked(True)
        self.can_remember = view.can_remember
        self.remember.setVisible(view.can_remember)
        row = QHBoxLayout()
        later, deny, ok = QPushButton("稍后"), QPushButton("拒绝"), QPushButton("授权")
        ok.setDefault(True)
        later.clicked.connect(self._later)
        deny.clicked.connect(self._deny)
        ok.clicked.connect(self._submit)
        row.addWidget(later)
        row.addStretch(1)
        row.addWidget(deny)
        row.addWidget(ok)
        for w in (title, msg, who, self.err, self.edit, self.remember):
            lay.addWidget(w)
        lay.addLayout(row)
        self._done = False

    def place(self) -> None:
        self.adjustSize()
        screen = QGuiApplication.screenAt(QCursor.pos()) or QGuiApplication.primaryScreen()
        geo = screen.availableGeometry()
        # X11 下生效; Wayland 下由 KWin 决定位置 (见 README)
        self.move(geo.right() - self.width() - MARGIN, geo.bottom() - self.height() - MARGIN)

    def show_card(self) -> None:
        self.place()
        self.show()
        self.raise_()
        self.activateWindow()
        self.edit.setFocus()

    def keyPressEvent(self, ev):  # noqa: N802
        if ev.key() == Qt.Key_Escape:
            self._later()
        else:
            super().keyPressEvent(ev)

    def _submit(self) -> None:
        if self._done:
            return
        self._done = True
        pw = self.edit.text()
        remember = self.remember.isChecked() and self.can_remember
        self.edit.clear()
        self.close()
        self.on_submit(pw, remember)

    def _deny(self) -> None:
        if not self._done:
            self._done = True
            self.close()
            self.on_deny()

    def _later(self) -> None:
        if not self._done:
            self._done = True
            self.close()
            self.on_later()


class CardPrompter:
    """Controller 的 prompter: 每个请求最多一张卡片。"""

    def __init__(self):
        self.cards: dict[str, PasswordCard] = {}

    def ask(self, pid, view, callback) -> None:
        self.close(pid)
        card = PasswordCard(
            view,
            on_submit=lambda pw, rem: (self.cards.pop(pid, None), callback(pw, rem)),
            on_deny=lambda: (self.cards.pop(pid, None), callback(None, False)),
            on_later=lambda: self.cards.pop(pid, None),   # 请求留在托盘里
        )
        self.cards[pid] = card
        card.show_card()

    def close(self, pid) -> None:
        card = self.cards.pop(pid, None)
        if card is not None:
            card._done = True
            card.close()


class Tray:
    def __init__(self, on_action, approvals_count):
        self.on_action = on_action
        self.approvals_count = approvals_count
        self.icon = QSystemTrayIcon(QIcon.fromTheme("security-medium", QIcon.fromTheme("dialog-password")))
        self.menu = QMenu()
        self.icon.setContextMenu(self.menu)
        self.icon.activated.connect(self._activated)
        self.items = []
        self.update([])
        self.icon.show()

    def _activated(self, reason) -> None:
        if reason == QSystemTrayIcon.Trigger:
            self.menu.popup(QCursor.pos())

    def update(self, items) -> None:
        self.items = list(items)
        m = self.menu
        m.clear()
        if not items:
            m.addAction("没有待处理的授权请求").setEnabled(False)
        for it in items:
            sub = m.addMenu(("⚠ " if it.high else "") + _short(it.title))
            for key, label in ((ALLOW, "允许"), (ALWAYS, "总是允许"), (DENY, "拒绝"), (RENOTIFY, "重新显示通知")):
                if key == ALWAYS and not it.can_always:
                    continue
                act = QAction(label, sub)
                act.triggered.connect(lambda _=False, i=it.id, k=key: self.on_action(i, k))
                sub.addAction(act)
        m.addSeparator()
        try:
            n = self.approvals_count()
        except Exception:  # noqa: BLE001
            n = "?"
        m.addAction(f"记忆授权 {n} 条 (hx-polkit-agent approvals 管理)").setEnabled(False)
        tip = f"hx-polkit-agent: {len(items)} 个待处理授权" if items else "hx-polkit-agent"
        self.icon.setToolTip(tip)
        self.icon.setIcon(QIcon.fromTheme("dialog-password" if items else "security-medium"))


def _short(text: str, n: int = 48) -> str:
    return text if len(text) <= n else text[: n - 1] + "…"
