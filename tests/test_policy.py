import xml.etree.ElementTree as ET
from pathlib import Path

POLICY = Path(__file__).resolve().parent.parent / "data" / "org.hx.archguard.policy"


def defaults():
    root = ET.parse(POLICY).getroot()
    return {a.get("id"): {d.tag: d.text for d in a.find("defaults")} for a in root.iter("action")}


def test_guard_changes_need_admin_even_in_the_active_session():
    # A blocked program runs as the same user in the same session; "yes" would let it rewrite its own rules
    acts = defaults()
    assert acts, "policy declares no action"
    for action, d in acts.items():
        assert d["allow_active"] == "auth_admin_keep", action
        assert d["allow_inactive"] in ("auth_admin", "auth_admin_keep"), action
        assert d["allow_any"] in ("auth_admin", "auth_admin_keep"), action


def test_daemon_checks_the_declared_action():
    src = (POLICY.parent.parent / "homed" / "src" / "daemon.h").read_text()
    assert set(defaults()) == {"org.hx.archguard.manage"}
    assert '"org.hx.archguard.manage"' in src
