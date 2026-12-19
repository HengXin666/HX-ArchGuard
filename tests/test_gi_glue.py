"""D-Bus agent / 通知 / logind / PolkitAgent.Session 适配层, 用假 gi 测。"""
import socket

import fake_gi
import pytest

from conftest import make_req
from hx_polkit_agent import dbus_agent, notify_dbus, system
from hx_polkit_agent.controller import NotifyView, SessionHandlers


class FakeController:
    def __init__(self, result=None, boom=False):
        self.result, self.boom = result, boom
        self.begun, self.cancelled = [], []

    def begin(self, req, done):
        if self.boom:
            raise RuntimeError("x")
        self.begun.append(req)
        if self.result:
            done(self.result)

    def cancel(self, cookie):
        self.cancelled.append(cookie)


class Reply:
    def __init__(self):
        self.state = None

    def ok(self):
        self.state = "ok"

    def error(self, name, msg):
        self.state = name


BEGIN_ARGS = ("org.x.act", "msg", "icon", {"program": "/usr/bin/t", "command_line": "/usr/bin/t a"}, "ck",
              [("unix-user", {"uid": 0}), ("unix-group", {"gid": 0}), ("unix-netgroup", {"name": "ng"})])


def test_parse_identities():
    ids = dbus_agent.parse_identities(BEGIN_ARGS[5])
    assert [(i.kind, i.uid, i.name) for i in ids] == [("user", 0, "root"), ("group", 0, "root"),
                                                      ("netgroup", -1, "ng")]


@pytest.mark.parametrize("result,expected", [
    ("authorized", "ok"), ("failed", "ok"),
    ("denied", dbus_agent.ERR_CANCELLED), ("timeout", dbus_agent.ERR_CANCELLED),
    ("cancelled", dbus_agent.ERR_CANCELLED),
])
def test_handler_maps_results(result, expected):
    ctl = FakeController(result)
    reply = Reply()
    dbus_agent.AgentHandler(ctl).call("BeginAuthentication", BEGIN_ARGS, reply)
    assert reply.state == expected
    req = ctl.begun[0]
    assert req.program == "/usr/bin/t" and req.cookie == "ck" and req.identities[0].uid == 0


def test_handler_internal_error_and_cancel():
    reply = Reply()
    dbus_agent.AgentHandler(FakeController(boom=True)).call("BeginAuthentication", BEGIN_ARGS, reply)
    assert reply.state == dbus_agent.ERR_FAILED
    ctl, reply = FakeController(), Reply()
    dbus_agent.AgentHandler(ctl).call("CancelAuthentication", ("ck",), reply)
    assert ctl.cancelled == ["ck"] and reply.state == "ok"


def test_gio_agent_register_dispatch_unregister(monkeypatch):
    g = fake_gi.install(monkeypatch)
    ctl = FakeController("authorized")
    agent = dbus_agent.GioAgent(ctl, "c7")
    agent.register()
    bus = g.buses["system"]
    dest, path, iface, method, params = bus.calls[-1]
    assert method == "RegisterAuthenticationAgent" and params.sig == "((sa{sv})ss)"
    assert params.unpack()[0] == ("unix-session", {"session-id": "c7"})
    assert params.unpack()[2] == dbus_agent.AGENT_PATH
    _iface, on_call = bus.objects[dbus_agent.AGENT_PATH]
    inv = fake_gi.Invocation()
    on_call(None, ":1.5", dbus_agent.AGENT_PATH, dbus_agent.AGENT_IFACE, "BeginAuthentication",
            fake_gi.Variant("(sssa{ss}sa(sa{sv}))", BEGIN_ARGS), inv)
    assert inv.value is None and inv.error is None and ctl.begun
    agent.unregister()
    assert bus.calls[-1][3] == "UnregisterAuthenticationAgent" and not bus.objects


def test_gio_agent_register_failure_raises(monkeypatch):
    g = fake_gi.install(monkeypatch)
    agent = dbus_agent.GioAgent(FakeController(), "c7")
    g.buses["system"].responses["RegisterAuthenticationAgent"] = g.GLib.Error("already registered")
    with pytest.raises(g.GLib.Error):
        agent.register()
    assert not agent.registered


def test_polkit_session_adapter(monkeypatch):
    fake_gi.install(monkeypatch)
    events = []
    h = SessionHandlers(request=lambda p, e: events.append(("req", p, e)),
                        show_error=lambda t: events.append(("err", t)),
                        show_info=lambda t: events.append(("info", t)),
                        completed=lambda g: events.append(("done", g)))
    Session = dbus_agent.polkit_session_factory()
    ident = make_req().identities[0]
    s = Session(ident, "ck", h)
    raw = fake_gi.AgentSession.last
    assert raw.identity.uid == 1000 and raw.cookie == "ck"
    s.initiate()
    raw.emit("request", "Password: ", False)
    s.response("pw")
    raw.emit("show-error", "bad")
    raw.emit("completed", True)
    raw.emit("completed", True)          # 断开后不会重复回调
    assert events == [("req", "Password: ", False), ("err", "bad"), ("done", True)]
    assert raw.responses == ["pw"]
    s2 = Session(ident, "ck2", h)
    s2.cancel()                          # 取消时不回调 completed
    assert events[-1] == ("done", True) and fake_gi.AgentSession.last.cancelled


def test_notify_args_and_signals(monkeypatch):
    view = NotifyView("t", "b", "", [("allow", "允许"), ("deny", "拒绝"), ("always", "总是允许")], False)
    args = notify_dbus.build_notify_args(view)
    assert args[5] == ["allow", "允许", "deny", "拒绝", "always", "总是允许"]
    assert args[6]["urgency"] == ("y", 1) and args[6]["resident"] == ("b", True)
    assert args[7] == 0 and args[2] == "dialog-password"

    g = fake_gi.install(monkeypatch)
    got = []
    n = notify_dbus.DBusNotifier(on_action=lambda i, k: got.append(("act", i, k)),
                                 on_closed=lambda i: got.append(("closed", i)))
    bus = g.buses["session"]
    bus.responses["Notify"] = fake_gi.Variant("(u)", (42,))
    assert n.show(view) == 42
    sent = bus.calls[-1][4]
    assert sent.sig == "(susssasa{sv}i)" and sent.value[6]["urgency"].sig == "y"
    cb = dict(bus.signals)
    cb["ActionInvoked"](None, None, None, None, "ActionInvoked", fake_gi.Variant("(us)", (42, "allow")), None)
    cb["ActionInvoked"](None, None, None, None, "ActionInvoked", fake_gi.Variant("(us)", (7, "allow")), None)
    cb["NotificationClosed"](None, None, None, None, "NotificationClosed", fake_gi.Variant("(uu)", (42, 2)), None)
    assert got == [("act", 42, "allow"), ("closed", 42)]
    n.close(42)
    assert bus.async_calls[-1][3] == "CloseNotification"
    bus.responses["Notify"] = g.GLib.Error("no server")
    assert n.show(view) is None


def test_find_session_id():
    assert system.find_session_id(1000, env={"XDG_SESSION_ID": "3"}) == "3"

    def call_display(dest, path, iface, method, sig, args):
        return {"GetUser": ("/u/1000",), "Get": (("c2", "/s/c2"),)}[method]
    assert system.find_session_id(1000, env={}, call=call_display) == "c2"

    def call_list(dest, path, iface, method, sig, args):
        if method == "GetUser":
            return ("/u/1000",)
        if method == "ListSessions":
            return ([("1", 1000, "hx", "", "/s/1"), ("5", 1000, "hx", "seat0", "/s/5"),
                     ("9", 1001, "x", "seat0", "/s/9")],)
        if args[1] == "Display":
            return (("", "/"),)
        return {("/s/1", "Type"): ("tty",), ("/s/1", "Active"): (True,),
                ("/s/5", "Type"): ("wayland",), ("/s/5", "Active"): (True,)}[(path, args[1])]
    assert system.find_session_id(1000, env={}, call=call_list) == "5"


def test_sd_notify(tmp_path):
    path = str(tmp_path / "notify.sock")
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    srv.bind(path)
    try:
        assert system.sd_notify("READY=1", env={"NOTIFY_SOCKET": path})
        assert srv.recv(100) == b"READY=1"
    finally:
        srv.close()
    assert not system.sd_notify("READY=1", env={})
