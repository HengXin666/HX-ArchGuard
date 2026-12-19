"""会话查找 (logind) 与 sd_notify。"""
from __future__ import annotations

import logging
import os
import socket

log = logging.getLogger(__name__)

LOGIN1 = "org.freedesktop.login1"
LOGIN1_PATH = "/org/freedesktop/login1"
PROPS = "org.freedesktop.DBus.Properties"


def find_session_id(uid: int, env: dict | None = None, call=None) -> str:
    """确定要注册的图形会话。

    systemd --user 服务通常没有 XDG_SESSION_ID, 所以依次尝试:
      1. 环境变量 XDG_SESSION_ID
      2. logind User.Display (用户的图形会话, polkit 也用它判断服务进程所在会话)
      3. 该用户 Active 的 wayland/x11 会话
    call(dest, path, iface, method, signature, args) -> 已解包的返回元组。
    """
    env = os.environ if env is None else env
    sid = env.get("XDG_SESSION_ID", "")
    if sid:
        return sid
    if call is None:
        call = gio_system_call()
    user_path = call(LOGIN1, LOGIN1_PATH, "org.freedesktop.login1.Manager", "GetUser", "(u)", (uid,))[0]
    display = call(LOGIN1, user_path, PROPS, "Get", "(ss)", ("org.freedesktop.login1.User", "Display"))[0]
    if display and display[0]:
        return display[0]
    sessions = call(LOGIN1, LOGIN1_PATH, "org.freedesktop.login1.Manager", "ListSessions", None, ())[0]
    for s_id, s_uid, _user, _seat, path in sessions:
        if s_uid != uid:
            continue
        stype = call(LOGIN1, path, PROPS, "Get", "(ss)", ("org.freedesktop.login1.Session", "Type"))[0]
        active = call(LOGIN1, path, PROPS, "Get", "(ss)", ("org.freedesktop.login1.Session", "Active"))[0]
        if active and stype in ("wayland", "x11"):
            return s_id
    raise RuntimeError("找不到当前用户的图形会话 (XDG_SESSION_ID / logind)")


def gio_system_call():
    from gi.repository import Gio, GLib
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)

    def call(dest, path, iface, method, sig, args):
        params = GLib.Variant(sig, args) if sig else None
        res = bus.call_sync(dest, path, iface, method, params, None, Gio.DBusCallFlags.NONE, 5000, None)
        return res.unpack()
    return call


def sd_notify(state: str, env: dict | None = None) -> bool:
    env = os.environ if env is None else env
    addr = env.get("NOTIFY_SOCKET")
    if not addr:
        return False
    if addr.startswith("@"):
        addr = "\0" + addr[1:]
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM | socket.SOCK_CLOEXEC) as s:
            s.connect(addr)
            s.sendall(state.encode())
        return True
    except OSError as e:
        log.warning("sd_notify 失败: %s", e)
        return False
