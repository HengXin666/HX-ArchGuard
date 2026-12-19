"""组装并运行 agent (真实模式或 --dry-run)。"""
from __future__ import annotations

import json
import logging
import os
import signal
import sys
from pathlib import Path

from .approvals import ApprovalStore
from .controller import Controller
from .risk import RiskClassifier, load_rules

log = logging.getLogger("hx-polkit-agent")

READY_LINE = "REGISTERED hx-polkit-agent for session"   # install.sh 检查这一行
DRYRUN_PASSWORD = "dryrun"


def config_dir() -> Path:
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return Path(base) / "hx-polkit-agent"


def setup_logging(verbose: bool = False) -> None:
    logging.basicConfig(level=logging.DEBUG if verbose else logging.INFO,
                        format="%(levelname)s %(name)s: %(message)s", stream=sys.stderr)


class NullNotifier:
    """没有通知服务时使用: 请求只出现在托盘里。"""

    def show(self, view):
        log.info("[通知] %s", view.title)
        return None

    def close(self, nid) -> None:
        pass

    def info(self, title, body) -> None:
        log.info("[通知] %s", title)


def _install_glib_pump(app) -> None:
    """Qt 的事件循环若不是基于 GLib 的, 定时推进 GLib 默认上下文, 以便 Gio D-Bus 回调运行。"""
    from PySide6.QtCore import QAbstractEventDispatcher, QTimer
    disp = QAbstractEventDispatcher.instance(app.thread())
    name = disp.metaObject().className() if disp else ""
    if "Glib" in name:
        log.debug("Qt 事件循环基于 GLib (%s)", name)
        return
    from gi.repository import GLib
    ctx = GLib.MainContext.default()
    timer = QTimer(app)
    timer.timeout.connect(lambda: [None for _ in range(64) if ctx.iteration(False)])
    timer.start(15)
    app._hx_glib_pump = timer
    log.info("Qt 事件分发器 %s 不是 GLib 的, 启用 GLib 轮询", name or "?")


def run(dry_run: bool = False, script: str | None = None, verbose: bool = False) -> int:
    setup_logging(verbose)
    from PySide6.QtCore import QTimer
    from PySide6.QtWidgets import QApplication

    from .ui_qt import CardPrompter, QtScheduler, Tray

    app = QApplication(sys.argv[:1])
    app.setApplicationName("hx-polkit-agent")
    app.setDesktopFileName("hx-polkit-agent")
    app.setQuitOnLastWindowClosed(False)

    have_gi = True
    try:
        import gi  # noqa: F401
        _install_glib_pump(app)
    except ImportError:
        have_gi = False
        if not dry_run:
            log.error("缺少 python-gobject, 无法运行")
            return 2

    cfg = config_dir()
    approvals = ApprovalStore(cfg / ("approvals.dryrun.json" if dry_run else "approvals.json"))
    classifier = RiskClassifier(load_rules(cfg / "rules.toml"))
    ctl: Controller | None = None

    def count():
        approvals.reload()
        return len(approvals.list())

    tray = Tray(on_action=lambda pid, key: ctl.on_action(pid, key), approvals_count=count)
    notifier = NullNotifier()
    if have_gi:
        try:
            from .notify_dbus import DBusNotifier
            notifier = DBusNotifier(on_action=lambda nid, key: ctl.on_notification_action(nid, key),
                                    on_closed=lambda nid: ctl.on_notification_closed(nid))
        except Exception as e:  # noqa: BLE001
            log.warning("通知服务不可用, 只用托盘: %s", e)

    if dry_run:
        from .fakes import fake_session_factory
        from .secrets_store import MemorySecretStore
        secrets, session_factory = MemorySecretStore(), fake_session_factory(DRYRUN_PASSWORD)
    else:
        from .dbus_agent import polkit_session_factory
        from .secrets_store import SecretToolStore
        secrets, session_factory = SecretToolStore(), polkit_session_factory()

    ctl = Controller(classifier=classifier, approvals=approvals, secrets=secrets, notifier=notifier,
                     prompter=CardPrompter(), tray=tray, scheduler=QtScheduler(),
                     session_factory=session_factory)

    agent = None
    if dry_run:
        _feed_dryrun(ctl, script, QTimer)
        log.info("dry-run: 不连接 polkit; 假密码为 %r; 记忆授权写入 %s",
                 DRYRUN_PASSWORD, approvals.path)
    else:
        from gi.repository import GLib

        from .dbus_agent import GioAgent
        from .system import find_session_id, sd_notify
        try:
            sid = find_session_id(os.getuid())
            agent = GioAgent(ctl, sid)
            agent.register()
        except (GLib.Error, RuntimeError) as e:
            msg = e.message if isinstance(e, GLib.Error) else str(e)
            log.error("注册 polkit agent 失败: %s", msg)
            if agent:
                agent.unregister()
            return 3
        log.info("%s %s", READY_LINE, sid)
        sd_notify(f"READY=1\nSTATUS=registered for session {sid}")

    # 让 Python 能及时处理 SIGTERM/SIGINT
    signal.signal(signal.SIGTERM, lambda *_: app.quit())
    signal.signal(signal.SIGINT, lambda *_: app.quit())
    wake = QTimer(app)
    wake.timeout.connect(lambda: None)
    wake.start(500)

    rc = app.exec()
    for pid in list(ctl.pending):
        ctl.on_action(pid, "deny")
    if agent:
        agent.unregister()
        log.info("已注销 polkit agent")
    return rc


SAMPLE_REQUESTS = [
    {"action_id": "org.freedesktop.NetworkManager.wifi.scan", "message": "扫描 Wi-Fi 网络"},
    {"action_id": "org.freedesktop.policykit.exec", "message": "以 root 运行 setcap",
     "program": "/usr/bin/setcap",
     "command_line": "/usr/bin/setcap cap_net_admin+ep " + os.path.expanduser("~/.local/share/demo/bin/tool")},
    {"action_id": "org.freedesktop.packagekit.package-install", "message": "安装软件包"},
    {"action_id": "org.freedesktop.policykit.exec", "message": "以 root 运行 rm", "program": "/usr/bin/rm",
     "command_line": "/usr/bin/rm -rf /etc/demo"},
]


def _feed_dryrun(ctl, script, QTimer) -> None:
    from .simulate import build_request
    specs = SAMPLE_REQUESTS
    if script:
        data = json.loads(Path(script).read_text("utf-8"))
        specs = [s["request"] if "request" in s else s for s in data.get("steps", data.get("requests", []))]
    import pwd
    me = pwd.getpwuid(os.getuid()).pw_name
    for n, spec in enumerate(specs, 1):
        req = build_request(spec, n, os.getuid(), me)
        QTimer.singleShot(1500 * n, lambda r=req: ctl.begin(r, lambda res, r=r: log.info(
            "dry-run 结果 %s: %s", r.action_id, res)))
