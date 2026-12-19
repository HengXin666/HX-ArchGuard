"""容器里没有 Polkit typelib: 用最小的假 gi 模块替代。"""
import sys
import types


class Variant:
    def __init__(self, sig, value):
        self.sig, self.value = sig, value

    def unpack(self):
        return _unpack(self.value)


def _unpack(v):
    if isinstance(v, Variant):
        return v.unpack()
    if isinstance(v, tuple):
        return tuple(_unpack(x) for x in v)
    if isinstance(v, list):
        return [_unpack(x) for x in v]
    if isinstance(v, dict):
        return {k: _unpack(x) for k, x in v.items()}
    return v


class GLibError(Exception):
    def __init__(self, message):
        super().__init__(message)
        self.message = message


class FakeBus:
    def __init__(self, kind):
        self.kind = kind
        self.calls = []          # (dest, path, iface, method, params)
        self.async_calls = []
        self.objects = {}
        self.signals = []
        self.responses = {}      # method -> Variant 或异常
        self._next = 1

    def call_sync(self, dest, path, iface, method, params, _rt, _flags, _timeout, _c):
        self.calls.append((dest, path, iface, method, params))
        r = self.responses.get(method)
        if isinstance(r, Exception):
            raise r
        return r if r is not None else Variant("()", ())

    def call(self, dest, path, iface, method, params, *rest):
        self.async_calls.append((dest, path, iface, method, params))

    def register_object(self, path, iface, on_call, _g, _s):
        self.objects[path] = (iface, on_call)
        self._next += 1
        return self._next

    def unregister_object(self, rid):
        self.objects.clear()

    def signal_subscribe(self, sender, iface, member, path, arg0, flags, cb, data):
        self.signals.append((member, cb))


class Invocation:
    def __init__(self):
        self.value = "unset"
        self.error = None

    def return_value(self, v):
        self.value = v

    def return_dbus_error(self, name, msg):
        self.error = (name, msg)


class FakeSignalObject:
    def __init__(self):
        self.handlers = {}
        self._n = 0

    def connect(self, name, cb):
        self._n += 1
        self.handlers[self._n] = (name, cb)
        return self._n

    def disconnect(self, hid):
        self.handlers.pop(hid, None)

    def emit(self, name, *args):
        for n, cb in list(self.handlers.values()):
            if n == name:
                cb(self, *args)


class AgentSession(FakeSignalObject):
    last = None

    def __init__(self, identity, cookie):
        super().__init__()
        self.identity, self.cookie = identity, cookie
        self.responses, self.initiated, self.cancelled = [], False, False
        AgentSession.last = self

    @classmethod
    def new(cls, identity, cookie):
        return cls(identity, cookie)

    def initiate(self):
        self.initiated = True

    def response(self, text):
        self.responses.append(text)

    def cancel(self):
        self.cancelled = True
        self.emit("completed", False)


class UnixUser:
    def __init__(self, uid):
        self.uid = uid

    @classmethod
    def new(cls, uid):
        return cls(uid)


def install(monkeypatch):
    gi = types.ModuleType("gi")
    gi.require_version = lambda name, ver: None
    repo = types.ModuleType("gi.repository")
    GLib = types.SimpleNamespace(Variant=Variant, Error=GLibError)
    buses = {}

    def bus_get_sync(kind, _c):
        return buses.setdefault(kind, FakeBus(kind))
    Gio = types.SimpleNamespace(
        bus_get_sync=bus_get_sync,
        BusType=types.SimpleNamespace(SYSTEM="system", SESSION="session"),
        DBusCallFlags=types.SimpleNamespace(NONE=0),
        DBusSignalFlags=types.SimpleNamespace(NONE=0),
        DBusNodeInfo=types.SimpleNamespace(
            new_for_xml=lambda xml: types.SimpleNamespace(interfaces=[types.SimpleNamespace(xml=xml)])),
    )
    repo.GLib, repo.Gio = GLib, Gio
    repo.Polkit = types.SimpleNamespace(UnixUser=UnixUser)
    repo.PolkitAgent = types.SimpleNamespace(Session=AgentSession)
    gi.repository = repo
    monkeypatch.setitem(sys.modules, "gi", gi)
    monkeypatch.setitem(sys.modules, "gi.repository", repo)
    return types.SimpleNamespace(buses=buses, GLib=GLib, Gio=Gio)
