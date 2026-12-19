"""org.freedesktop.Notifications 客户端 (Gio, 会话总线)。"""
from __future__ import annotations

import logging

log = logging.getLogger(__name__)

NAME = "org.freedesktop.Notifications"
PATH = "/org/freedesktop/Notifications"
IFACE = "org.freedesktop.Notifications"
APP = "hx-polkit-agent"


def build_notify_args(view, replaces: int = 0) -> tuple:
    """生成 Notify 的参数 (纯函数, 便于测试)。hints 的值是 (签名, 值)。"""
    actions: list[str] = []
    for key, label in view.actions:
        actions += [key, label]
    hints = {
        "urgency": ("y", 1),            # normal
        "resident": ("b", True),        # 点了按钮也不消失, 由我们在结束时关闭
        "desktop-entry": ("s", APP),
        "category": ("s", "x-hx.auth"),
    }
    return (APP, replaces, view.icon or "dialog-password", view.title, view.body, actions, hints, 0)


class DBusNotifier:
    def __init__(self, on_action, on_closed):
        from gi.repository import Gio, GLib
        self.Gio, self.GLib = Gio, GLib
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        self.on_action, self.on_closed = on_action, on_closed
        self.mine: set[int] = set()
        self.bus.signal_subscribe(NAME, IFACE, "ActionInvoked", PATH, None, Gio.DBusSignalFlags.NONE,
                                  self._on_signal, None)
        self.bus.signal_subscribe(NAME, IFACE, "NotificationClosed", PATH, None, Gio.DBusSignalFlags.NONE,
                                  self._on_signal, None)

    def _variant_args(self, args: tuple):
        GLib = self.GLib
        app, rep, icon, summary, body, actions, hints, timeout = args
        vh = {k: GLib.Variant(sig, val) for k, (sig, val) in hints.items()}
        return GLib.Variant("(susssasa{sv}i)", (app, rep, icon, summary, body, actions, vh, timeout))

    def show(self, view):
        try:
            res = self.bus.call_sync(NAME, PATH, IFACE, "Notify", self._variant_args(build_notify_args(view)),
                                     None, self.Gio.DBusCallFlags.NONE, 5000, None)
        except self.GLib.Error as e:
            log.warning("发送通知失败 (请求仍在托盘里): %s", e.message)
            return None
        nid = res.unpack()[0]
        self.mine.add(nid)
        return nid

    def close(self, nid) -> None:
        if nid is None:
            return
        self.mine.discard(nid)
        self.bus.call(NAME, PATH, IFACE, "CloseNotification", self.GLib.Variant("(u)", (nid,)),
                      None, self.Gio.DBusCallFlags.NONE, 3000, None, None, None)

    def info(self, title: str, body: str) -> None:
        args = list(build_notify_args(_Info(title, body)))
        args[6] = {"urgency": ("y", 1), "transient": ("b", True), "desktop-entry": ("s", APP)}
        args[7] = 8000
        self.bus.call(NAME, PATH, IFACE, "Notify", self._variant_args(tuple(args)), None,
                      self.Gio.DBusCallFlags.NONE, 3000, None, None, None)

    def _on_signal(self, _conn, _sender, _path, _iface, signal, params, _data):
        handle_signal(signal, params.unpack(), self.mine, self.on_action, self.on_closed)


class _Info:
    def __init__(self, title, body):
        self.title, self.body, self.icon, self.actions = title, body, "dialog-information", []


def handle_signal(signal: str, args: tuple, mine: set, on_action, on_closed) -> None:
    """只处理我们自己发出的通知 (纯函数)。"""
    nid = args[0]
    if nid not in mine:
        return
    if signal == "ActionInvoked":
        on_action(nid, args[1])
    elif signal == "NotificationClosed":
        mine.discard(nid)
        on_closed(nid)
