import logging

from conftest import make_req
from hx_polkit_agent.controller import ALWAYS, DENY, RENOTIFY
from hx_polkit_agent.fakes import FakeSession

PK = "org.freedesktop.policykit.exec"
WIFI = "org.freedesktop.NetworkManager.wifi.scan"
PKG = "org.freedesktop.packagekit.package-install"


def only_notification(env):
    assert len(env.notifier.shown) == 1
    return next(iter(env.notifier.shown.items()))


def test_first_time_password_once_then_single_click(make_env):
    env = make_env()
    r1 = make_req(WIFI, cookie="a")
    pid = env.begin(r1)
    nid, view = only_notification(env)
    assert [k for k, _ in view.actions] == ["allow", "deny", "always"]
    env.ctl.on_notification_action(nid, "allow")
    assert pid in env.prompter.asks                      # 没有已保存密码 -> 卡片
    assert env.prompter.asks[pid][0].can_remember
    env.prompter.answer(pid, "pw", remember=True)
    assert env.results["a"] == "authorized"
    assert env.secrets.get("hx") == "pw"                  # 只输入一次
    assert env.notifier.shown == {}                       # 结束后关闭通知
    # 第二个不同请求: 一次点击, 不再弹卡片
    r2 = make_req("org.freedesktop.login1.reboot", cookie="b")
    pid2 = env.begin(r2)
    nid2, _ = only_notification(env)
    env.ctl.on_notification_action(nid2, "allow")
    assert pid2 not in env.prompter.asks
    assert env.results["b"] == "authorized"
    assert FakeSession.created[-1].responses == ["pw"]


def test_remember_false_does_not_store(make_env):
    env = make_env()
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    env.prompter.answer(pid, "pw", remember=False)
    assert env.results["a"] == "authorized" and env.secrets.get("hx") is None


def test_always_then_identical_is_silent(make_env):
    env = make_env(stored="pw")
    pid = env.begin(make_req(PK, "/usr/bin/tool", "/usr/bin/tool a", cookie="a"))
    env.ctl.on_action(pid, ALWAYS)
    assert env.results["a"] == "authorized"
    assert len(env.approvals.list()) == 1
    shown_before = len(env.notifier.history)
    env.begin(make_req(PK, "/usr/bin/tool", "/usr/bin/tool a", cookie="b"))
    assert env.results["b"] == "authorized"
    assert len(env.notifier.history) == shown_before and not env.prompter.asks
    # 命令行不同 -> 不静默
    env.begin(make_req(PK, "/usr/bin/tool", "/usr/bin/tool b", cookie="c"))
    assert "c" not in env.results and len(env.notifier.shown) == 1


def test_approved_but_no_password_falls_back_to_card(make_env):
    env = make_env()
    env.approvals.add(make_req(WIFI))
    pid = env.begin(make_req(WIFI, cookie="a"))
    assert "a" not in env.results
    assert env.notifier.shown            # 需要用户, 不静默
    env.ctl.on_action(pid, "allow")
    assert pid in env.prompter.asks


def test_high_risk_never_remembered_or_silent(make_env):
    env = make_env(stored="pw")
    req = make_req(PKG, cookie="a")
    pid = env.begin(req)
    nid, view = only_notification(env)
    assert view.high and [k for k, _ in view.actions] == ["allow", "deny"]
    env.ctl.on_action(pid, ALWAYS)       # 即使通过托盘等方式发来 always 也不记忆
    assert env.results["a"] == "authorized"
    assert env.approvals.list() == []
    # 就算记忆文件里被手动加了这条, 也必须再次点击
    env.approvals.add(make_req(PKG))
    env.begin(make_req(PKG, cookie="b"))
    assert "b" not in env.results and len(env.notifier.shown) == 1


def test_wrong_stored_password_is_dropped_and_card_shown(make_env):
    env = make_env(stored="old")
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    assert env.secrets.get("hx") is None
    view = env.prompter.asks[pid][0]
    assert "无效" in view.error
    env.prompter.answer(pid, "pw")
    assert env.results["a"] == "authorized" and env.secrets.get("hx") == "pw"


def test_silent_with_stale_password_asks_card(make_env):
    env = make_env(stored="old")
    env.approvals.add(make_req(WIFI))
    pid = env.begin(make_req(WIFI, cookie="a"))
    assert pid in env.prompter.asks and env.secrets.get("hx") is None
    env.prompter.answer(pid, "pw")
    assert env.results["a"] == "authorized"


def test_three_wrong_card_attempts_fail(make_env):
    env = make_env()
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    for _ in range(2):
        env.prompter.answer(pid, "bad")
        assert "错误" in env.prompter.asks[pid][0].error
    env.prompter.answer(pid, "bad")
    assert env.results["a"] == "failed" and env.secrets.get("hx") is None


def test_other_identity_uses_card_and_never_stores(make_env):
    env = make_env(stored="pw")
    pid = env.begin(make_req(WIFI, uid=0, cookie="a"))
    env.ctl.on_action(pid, "allow")
    view = env.prompter.asks[pid][0]
    assert not view.can_remember and view.identity == "root"
    env.prompter.answer(pid, "pw", remember=True)
    assert env.results["a"] == "authorized"
    assert env.secrets.data == {"hx": "pw"}


def test_other_identity_always_not_silent_without_password(make_env):
    env = make_env(stored="pw")
    pid = env.begin(make_req(WIFI, uid=0, cookie="a"))
    env.ctl.on_action(pid, ALWAYS)
    env.prompter.answer(pid, "pw")
    env.begin(make_req(WIFI, uid=0, cookie="b"))
    assert "b" not in env.results       # 别的身份没有保存的密码, 不能静默


def test_deny_and_card_cancel(make_env):
    env = make_env()
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, DENY)
    assert env.results["a"] == "denied" and env.notifier.shown == {}
    pid = env.begin(make_req(WIFI, cookie="b"))
    env.ctl.on_action(pid, "allow")
    env.prompter.answer(pid, None)
    assert env.results["b"] == "denied"


def test_timeout_after_five_minutes(make_env):
    env = make_env()
    env.begin(make_req(WIFI, cookie="a"))
    env.sched.advance(299)
    assert "a" not in env.results
    env.sched.advance(2)
    assert env.results["a"] == "timeout"
    assert env.notifier.shown == {} and env.notifier.infos
    assert env.tray.items == []


def test_timer_cancelled_on_finish(make_env):
    env = make_env(stored="pw")
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    env.sched.advance(400)
    assert env.results["a"] == "authorized"


def test_polkit_cancel_cancels_session(make_env):
    env = make_env()
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    env.ctl.cancel("a")
    assert env.results["a"] == "cancelled" and pid not in env.prompter.asks


def test_notification_closed_keeps_request_in_tray(make_env):
    env = make_env(stored="pw")
    pid = env.begin(make_req(WIFI, cookie="a"))
    nid, _ = only_notification(env)
    env.notifier.shown.pop(nid)                        # 用户在 Plasma 里关掉了通知
    env.ctl.on_notification_closed(nid)
    assert [i.id for i in env.tray.items] == [pid]
    env.ctl.on_notification_action(nid, "allow")       # 旧 id 不再有效
    assert "a" not in env.results
    env.ctl.on_action(pid, RENOTIFY)
    assert len(env.notifier.shown) == 1
    env.ctl.on_action(pid, "allow")                    # 托盘里点允许
    assert env.results["a"] == "authorized"


def test_unknown_notification_and_double_click_ignored(make_env):
    env = make_env(stored="pw")
    env.ctl.on_notification_action(999, "allow")
    pid = env.begin(make_req(WIFI, cookie="a"))
    env.ctl.on_action(pid, "allow")
    env.ctl.on_action(pid, "allow")
    assert len(FakeSession.created) == 1


def test_no_user_identity_fails(make_env):
    env = make_env()
    req = make_req(WIFI, cookie="a")
    req.identities = []
    env.begin(req)
    assert env.results["a"] == "failed"


def test_logs_never_contain_password_or_cmdline(make_env, caplog):
    caplog.set_level(logging.DEBUG)
    env = make_env(stored="S3cr3t-pw")
    pid = env.begin(make_req(PK, "/usr/bin/tool", "/usr/bin/tool --api-key TOPSECRET", cookie="a"))
    env.ctl.on_action(pid, "allow")
    pid = env.begin(make_req(WIFI, cookie="b"))
    env.secrets.clear("hx")
    env.ctl.on_action(pid, "allow")
    env.prompter.answer(pid, "Typed-pw-9")
    text = caplog.text
    for secret in ("S3cr3t-pw", "TOPSECRET", "Typed-pw-9"):
        assert secret not in text
