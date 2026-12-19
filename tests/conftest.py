import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from hx_polkit_agent.approvals import ApprovalStore  # noqa: E402
from hx_polkit_agent.controller import Controller  # noqa: E402
from hx_polkit_agent.fakes import (FakeSession, ManualScheduler, RecordingNotifier,  # noqa: E402
                                   RecordingTray, ScriptedPrompter, fake_session_factory)
from hx_polkit_agent.request import AuthRequest, Identity  # noqa: E402
from hx_polkit_agent.risk import RiskClassifier, load_rules  # noqa: E402
from hx_polkit_agent.secrets_store import MemorySecretStore  # noqa: E402

UID = 1000
HOME = "/home/hx"


def make_req(action="org.example.do", program="", cmdline="", uid=UID, cookie="c1", user=""):
    details = {}
    if program:
        details["program"] = program
        details["command_line"] = cmdline or program
    if user:
        details["user"] = user
    name = "hx" if uid == UID else ("root" if uid == 0 else str(uid))
    return AuthRequest(action, f"msg {action}", "", cookie, details, [Identity("user", uid, name)])


class Env:
    def __init__(self, tmp_path, stored=None, correct="pw"):
        self.sched = ManualScheduler()
        self.notifier = RecordingNotifier()
        self.prompter = ScriptedPrompter()
        self.tray = RecordingTray()
        self.secrets = MemorySecretStore({"hx": stored} if stored else {})
        self.approvals = ApprovalStore(tmp_path / "approvals.json")
        FakeSession.created.clear()
        self.ctl = Controller(
            classifier=RiskClassifier(load_rules(), home=HOME), approvals=self.approvals,
            secrets=self.secrets, notifier=self.notifier, prompter=self.prompter, tray=self.tray,
            scheduler=self.sched, session_factory=fake_session_factory(correct), my_uid=UID, my_name="hx",
        )
        self.results = {}

    def begin(self, req):
        self.ctl.begin(req, lambda r, c=req.cookie: self.results.__setitem__(c, r))
        return req.short_id()

    def click(self, req, key):
        nid = next(n for n, v in self.notifier.shown.items())
        self.ctl.on_notification_action(nid, key)


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


@pytest.fixture
def make_env(tmp_path):
    return lambda **kw: Env(tmp_path, **kw)
