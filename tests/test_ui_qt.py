"""PySide6 卡片与托盘 (offscreen); 没装 PySide6 时跳过。"""
import os

import pytest

pytest.importorskip("PySide6.QtWidgets")
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import Qt  # noqa: E402
from PySide6.QtWidgets import QApplication  # noqa: E402

from hx_polkit_agent.controller import PendingView, PromptView  # noqa: E402


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def test_card_submit_later_deny(app):
    from hx_polkit_agent.ui_qt import CardPrompter
    got = []
    cp = CardPrompter()
    cp.ask("p1", PromptView("t", "m", "hx"), lambda pw, r: got.append((pw, r)))
    card = cp.cards["p1"]
    assert not card.isModal() and card.windowModality() == Qt.NonModal
    assert card.edit.echoMode() == card.edit.EchoMode.Password
    card.edit.setText("abc")
    card._submit()
    assert got == [("abc", True)] and "p1" not in cp.cards
    cp.ask("p2", PromptView("t", "m", "root", can_remember=False), lambda pw, r: got.append((pw, r)))
    cp.cards["p2"].edit.setText("x")
    cp.cards["p2"]._submit()
    assert got[-1] == ("x", False)
    cp.ask("p3", PromptView("t", "m", "hx"), lambda pw, r: got.append((pw, r)))
    cp.cards["p3"]._later()                       # 稍后: 不回调, 请求留在托盘
    assert len(got) == 2 and "p3" not in cp.cards
    cp.ask("p4", PromptView("t", "m", "hx"), lambda pw, r: got.append((pw, r)))
    cp.cards["p4"]._deny()
    assert got[-1] == (None, False)
    cp.ask("p5", PromptView("t", "m", "hx"), lambda pw, r: got.append((pw, r)))
    cp.close("p5")                                # 由 Controller 关闭时不回调
    assert len(got) == 3


def test_tray_menu(app):
    from hx_polkit_agent.ui_qt import Tray
    got = []
    t = Tray(lambda i, k: got.append((i, k)), lambda: 2)
    t.update([PendingView("a", "安装软件包", True, False), PendingView("b", "扫描", False, True)])
    subs = [a.menu() for a in t.menu.actions() if a.menu()]
    assert [a.text() for a in subs[0].actions()] == ["允许", "拒绝", "重新显示通知"]
    assert [a.text() for a in subs[1].actions()] == ["允许", "总是允许", "拒绝", "重新显示通知"]
    subs[1].actions()[1].trigger()
    assert got == [("b", "always")]
    t.update([])
    assert "没有待处理" in t.menu.actions()[0].text()


def test_qt_scheduler(app):
    from PySide6.QtCore import QEventLoop, QTimer

    from hx_polkit_agent.ui_qt import QtScheduler
    fired = []
    s = QtScheduler()
    s.call_later(0.01, lambda: fired.append(1))
    t = s.call_later(0.01, lambda: fired.append(2))
    t.cancel()
    loop = QEventLoop()
    QTimer.singleShot(100, loop.quit)
    loop.exec()
    assert fired == [1]
