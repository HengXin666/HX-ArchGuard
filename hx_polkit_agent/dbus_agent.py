"""在系统总线上实现 org.freedesktop.PolicyKit1.AuthenticationAgent。

没有走 PolkitAgent.Listener 的 Python 子类: PyGObject 对带 GAsyncReadyCallback 的
异步 vfunc 支持不稳定。这里直接导出 polkit 文档化的 D-Bus 接口 (与 Listener 内部做的
事情一致), 只借用 PolkitAgent.Session 去驱动 polkit-agent-helper-1。

纯逻辑部分 (AgentHandler / parse_identities) 不依赖 GI, 可以单测。
"""
from __future__ import annotations

import logging
from .procinfo import enrich
import os

from .controller import AUTHORIZED, FAILED
from .request import AuthRequest, Identity

log = logging.getLogger(__name__)

AGENT_PATH = "/org/hx/PolkitAgent"
AGENT_IFACE = "org.freedesktop.PolicyKit1.AuthenticationAgent"
AUTHORITY_NAME = "org.freedesktop.PolicyKit1"
AUTHORITY_PATH = "/org/freedesktop/PolicyKit1/Authority"
AUTHORITY_IFACE = "org.freedesktop.PolicyKit1.Authority"
ERR_CANCELLED = "org.freedesktop.PolicyKit1.Error.Cancelled"
ERR_FAILED = "org.freedesktop.PolicyKit1.Error.Failed"

INTROSPECTION = f"""
<node>
  <interface name="{AGENT_IFACE}">
    <method name="BeginAuthentication">
      <arg type="s" name="action_id" direction="in"/>
      <arg type="s" name="message" direction="in"/>
      <arg type="s" name="icon_name" direction="in"/>
      <arg type="a{{ss}}" name="details" direction="in"/>
      <arg type="s" name="cookie" direction="in"/>
      <arg type="a(sa{{sv}})" name="identities" direction="in"/>
    </method>
    <method name="CancelAuthentication">
      <arg type="s" name="cookie" direction="in"/>
    </method>
  </interface>
</node>
"""


def _name_for_uid(uid: int) -> str:
    try:
        import pwd
        return pwd.getpwuid(uid).pw_name
    except KeyError:
        return str(uid)


def _name_for_gid(gid: int) -> str:
    try:
        import grp
        return grp.getgrgid(gid).gr_name
    except KeyError:
        return str(gid)


def parse_identities(raw) -> list[Identity]:
    """a(sa{sv}) (已解包为 Python 值) -> Identity 列表。"""
    out = []
    for kind, props in raw:
        if kind == "unix-user" and "uid" in props:
            uid = int(props["uid"])
            out.append(Identity("user", uid, _name_for_uid(uid)))
        elif kind == "unix-group" and "gid" in props:
            gid = int(props["gid"])
            out.append(Identity("group", gid, _name_for_gid(gid)))
        elif kind == "unix-netgroup":
            out.append(Identity("netgroup", -1, str(props.get("name", ""))))
    return out


class AgentHandler:
    """把 D-Bus 方法调用翻译成 Controller 调用。reply 对象需要 ok() / error(name, msg)。"""

    def __init__(self, controller):
        self.controller = controller

    def call(self, method: str, args: tuple, reply) -> None:
        if method == "BeginAuthentication":
            action_id, message, icon_name, details, cookie, identities = args
            req = AuthRequest(action_id=action_id, message=message, icon_name=icon_name,
                              cookie=cookie, details=enrich(dict(details)),
                              identities=parse_identities(identities))

            def done(result: str) -> None:
                if result in (AUTHORIZED, FAILED):
                    # 正常结束; 是否获得授权由 polkit 根据 helper 的结果判断
                    reply.ok()
                else:
                    reply.error(ERR_CANCELLED, f"Authentication {result}")
            try:
                self.controller.begin(req, done)
            except Exception:  # noqa: BLE001 - 绝不能让 polkit 一直挂着
                log.exception("处理 BeginAuthentication 出错")
                reply.error(ERR_FAILED, "agent internal error")
        elif method == "CancelAuthentication":
            (cookie,) = args
            self.controller.cancel(cookie)
            reply.ok()
        else:
            reply.error("org.freedesktop.DBus.Error.UnknownMethod", method)


# ====================== 以下需要 GI ======================

class _GioReply:
    def __init__(self, invocation):
        self.inv = invocation
        self.sent = False

    def ok(self) -> None:
        if not self.sent:
            self.sent = True
            self.inv.return_value(None)

    def error(self, name: str, msg: str) -> None:
        if not self.sent:
            self.sent = True
            self.inv.return_dbus_error(name, msg)


class GioAgent:
    """导出 agent 对象并向 polkit authority 注册。"""

    def __init__(self, controller, session_id: str):
        from gi.repository import Gio, GLib  # noqa: F401
        self.Gio, self.GLib = Gio, GLib
        self.handler = AgentHandler(controller)
        self.session_id = session_id
        self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        self.reg_id = 0
        self.registered = False

    def _subject(self) -> tuple:
        return ("unix-session", {"session-id": self.GLib.Variant("s", self.session_id)})

    def register(self) -> None:
        Gio, GLib = self.Gio, self.GLib
        node = Gio.DBusNodeInfo.new_for_xml(INTROSPECTION)

        def on_call(_conn, _sender, _path, _iface, method, params, invocation):
            self.handler.call(method, tuple(params.unpack()), _GioReply(invocation))

        self.reg_id = self.bus.register_object(AGENT_PATH, node.interfaces[0], on_call, None, None)
        locale = os.environ.get("LANG", "zh_CN.UTF-8")
        args = GLib.Variant("((sa{sv})ss)", (self._subject(), locale, AGENT_PATH))
        # 与 polkit 自带 Listener 一样同步注册; 失败会抛 GLib.Error
        self.bus.call_sync(AUTHORITY_NAME, AUTHORITY_PATH, AUTHORITY_IFACE, "RegisterAuthenticationAgent",
                           args, None, Gio.DBusCallFlags.NONE, 10000, None)
        self.registered = True

    def unregister(self) -> None:
        Gio, GLib = self.Gio, self.GLib
        if self.registered:
            try:
                args = GLib.Variant("((sa{sv})s)", (self._subject(), AGENT_PATH))
                self.bus.call_sync(AUTHORITY_NAME, AUTHORITY_PATH, AUTHORITY_IFACE,
                                   "UnregisterAuthenticationAgent", args, None,
                                   Gio.DBusCallFlags.NONE, 3000, None)
            except GLib.Error as e:
                log.warning("注销 agent 失败: %s", e.message)
            self.registered = False
        if self.reg_id:
            self.bus.unregister_object(self.reg_id)
            self.reg_id = 0


def polkit_session_factory():
    """返回 session_factory(identity, cookie, handlers), 使用 PolkitAgent.Session。"""
    import gi
    gi.require_version("Polkit", "1.0")
    gi.require_version("PolkitAgent", "1.0")
    from gi.repository import Polkit, PolkitAgent

    class _Session:
        def __init__(self, identity: Identity, cookie: str, h):
            self.s = PolkitAgent.Session.new(Polkit.UnixUser.new(identity.uid), cookie)
            self.ids = [
                self.s.connect("request", lambda _s, prompt, echo: h.request(prompt, bool(echo))),
                self.s.connect("show-error", lambda _s, text: h.show_error(text)),
                self.s.connect("show-info", lambda _s, text: h.show_info(text)),
                self.s.connect("completed", lambda _s, gained: self._completed(h, bool(gained))),
            ]

        def _completed(self, h, gained: bool) -> None:
            self._disconnect()
            h.completed(gained)

        def _disconnect(self) -> None:
            for i in self.ids:
                try:
                    self.s.disconnect(i)
                except TypeError:
                    pass
            self.ids = []

        def initiate(self) -> None:
            self.s.initiate()

        def response(self, text: str) -> None:
            self.s.response(text)

        def cancel(self) -> None:
            self._disconnect()
            self.s.cancel()

    return _Session
