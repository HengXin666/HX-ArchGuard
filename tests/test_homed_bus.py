"""hx-archguard-homed (BPF replaced by a fifo) on a private dbus-daemon: enforce routes denied creates to
a session agent and falls back to audit when no agent answers"""
import os
import shutil
import subprocess
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
TOOL = "/usr/bin/touch"

BUS_CONF = """<busconfig><type>session</type><listen>unix:dir={dir}</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/>
</policy></busconfig>"""

needs = [shutil.which(x) for x in ("dbus-daemon", "make", "cc", "pkg-config")]
pytestmark = pytest.mark.skipif(not all(needs) or not os.path.exists(TOOL), reason="needs dbus-daemon and a C toolchain")


@pytest.fixture(scope="module")
def build(tmp_path_factory):
    out = tmp_path_factory.mktemp("build")
    r = subprocess.run(["make", "-s", "-C", str(ROOT / "homed"), "fake", f"O={out}"], capture_output=True, text=True)
    if r.returncode:
        pytest.skip(f"fake daemon does not build here: {r.stderr[-400:]}")
    return out


class Guard:
    def __init__(self, build, tmp):
        self.cli_path = str(build / "hx-archguard")
        (tmp / "home").mkdir()
        (tmp / "bus.conf").write_text(BUS_CONF.format(dir=tmp))
        self.bus = subprocess.Popen(["dbus-daemon", f"--config-file={tmp / 'bus.conf'}", "--nofork", "--print-address=1"],
                                    stdout=subprocess.PIPE, text=True)
        self.addr = self.bus.stdout.readline().strip()
        self.fifo = tmp / "events"
        os.mkfifo(self.fifo)
        self.conf = tmp / "homed.conf"
        self.conf.write_text(f"target = {tmp / 'home'}\nrules = {tmp / 'rules.json'}\nmode = enforce\nagent_timeout = 1\n")
        env = dict(os.environ, HG_FAKE_EVENTS=str(self.fifo))
        self.daemon = subprocess.Popen([str(build / "hx-archguard-homed-fake"), "--config", str(self.conf),
                                        "--bus-address", self.addr, "--no-polkit"], env=env,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        self.writer = open(self.fifo, "w")
        self.agents = []
        self.wait_for(lambda: self.cli("mode", check=False).returncode == 0)

    def cli(self, *args, check=True):
        r = subprocess.run([self.cli_path, "--bus-address", self.addr, *args], capture_output=True, text=True, timeout=10)
        assert not check or r.returncode == 0, r.stderr
        return r

    def mode(self):
        return self.cli("mode").stdout.strip()

    def attempt(self, name, op="mkdir"):
        before = self.last_id()
        self.writer.write(f"{op} {name} {TOOL}\n")
        self.writer.flush()
        self.wait_for(lambda: self.last_id() > before)
        return self.cli("events", "-n", "1").stdout.split()[3]

    def last_id(self):
        out = self.cli("events", "-n", "1").stdout.split()
        return int(out[2][1:]) if out else 0

    def agent(self, *args):
        p = subprocess.Popen([self.cli_path, "--bus-address", self.addr, "watch", *args],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.agents.append(p)
        self.wait_for(lambda: self.mode() == "enforce")
        return p

    @staticmethod
    def wait_for(cond, timeout=5.0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if cond():
                return
            time.sleep(0.05)
        raise AssertionError("timed out")

    def close(self):
        for p in self.agents + [self.daemon, self.bus]:
            p.kill()
            p.wait()
        self.writer.close()


@pytest.fixture
def guard(build, tmp_path):
    g = Guard(build, tmp_path)
    yield g
    g.close()


def test_enforce_without_agent_only_records(guard):
    assert guard.mode() == "enforce (effective audit: no session agent)"
    assert guard.attempt(".foo") == "would-deny"


def test_answering_agent_keeps_enforce_and_sees_each_denial(guard):
    agent = guard.agent()
    assert guard.attempt(".foo") == "denied"
    assert ".foo" in agent.stdout.readline()
    time.sleep(1.5)  # past agent_timeout: the answer arrived
    assert guard.mode() == "enforce"
    guard.cli("allow", TOOL, ".foo")
    assert guard.attempt(".foo") == "allowed"
    guard.cli("allow", "*", ".tmp-*")
    assert guard.attempt(".tmp-x1", op="create") == "allowed"


def test_agent_leaving_the_bus_falls_back_at_once(guard):
    agent = guard.agent()
    agent.kill()
    guard.wait_for(lambda: guard.mode() == "enforce (effective audit: no session agent)")
    assert guard.attempt(".foo") == "would-deny"
    guard.agent()
    assert guard.attempt(".foo") == "denied"


def test_silent_agent_times_out_to_audit(guard):
    guard.agent("--no-ack")
    assert guard.attempt(".foo") == "denied"
    guard.wait_for(lambda: guard.mode() == "enforce (effective audit: session agent did not answer)", timeout=4)
    assert guard.attempt(".bar") == "would-deny"


@pytest.mark.skipif(not shutil.which("busctl"), reason="needs busctl")
def test_ack_needs_registration(guard):
    r = subprocess.run(["busctl", f"--address={guard.addr}", "call", "org.hx.ArchGuard1", "/org/hx/ArchGuard1",
                        "org.hx.ArchGuard1.Home", "AckEvent", "t", "1"], capture_output=True, text=True)
    assert r.returncode != 0 and "denied" in r.stderr.lower()


def test_rollback_persists_audit(guard):
    guard.agent()
    r = guard.cli("mode", "audit", "--persist", "--config", str(guard.conf))
    assert "mode = audit" in r.stdout
    assert guard.mode() == "audit"
    assert "mode = audit\n" in guard.conf.read_text() and "enforce" not in guard.conf.read_text()
    assert guard.attempt(".foo") == "would-deny"
