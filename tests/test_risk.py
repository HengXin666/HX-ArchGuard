import pytest

from conftest import HOME, make_req
from hx_polkit_agent.risk import RiskClassifier, load_rules

PK = "org.freedesktop.policykit.exec"


@pytest.fixture(scope="module")
def clf():
    return RiskClassifier(load_rules(), home=HOME)


HIGH = [
    ("org.freedesktop.packagekit.package-install", "", ""),
    ("org.freedesktop.packagekit.package-remove", "", ""),
    ("org.freedesktop.packagekit.system-update", "", ""),
    ("org.archlinux.pkexec.pacman", "/usr/bin/pacman", "/usr/bin/pacman -Syu"),
    (PK, "/usr/bin/pacman", "/usr/bin/pacman -S foo"),
    (PK, "/usr/bin/paru", "/usr/bin/paru -Syu"),
    ("org.freedesktop.udisks2.format", "", ""),
    ("org.freedesktop.udisks2.format-other-seat", "", ""),
    ("org.freedesktop.udisks2.modify-device", "", ""),
    ("org.freedesktop.udisks2.encrypted-unlock-system", "", ""),
    ("org.freedesktop.udisks2.filesystem-mount-system", "", ""),
    (PK, "/usr/bin/gparted", "/usr/bin/gparted"),
    (PK, "/usr/bin/mkfs.ext4", "/usr/bin/mkfs.ext4 /dev/sdb1"),
    ("org.freedesktop.accounts.user-administration", "", ""),
    ("org.freedesktop.accounts.change-own-password", "", ""),
    (PK, "/usr/bin/passwd", "/usr/bin/passwd root"),
    ("org.freedesktop.systemd1.manage-unit-files", "", ""),
    (PK, "/usr/bin/systemctl", "/usr/bin/systemctl mask sshd"),
    ("org.freedesktop.fwupd.update-internal", "", ""),
    ("org.hx.archguard.manage", "", ""),
    ("org.freedesktop.NetworkManager.settings.modify.system", "", ""),
    ("org.kde.kcontrol.kcmgrub2.save", "", ""),
    (PK, "/usr/bin/grub-mkconfig", "/usr/bin/grub-mkconfig -o /boot/grub/grub.cfg"),
    (PK, "/usr/bin/bash", "/usr/bin/bash"),
    (PK, "/usr/bin/nvim", f"/usr/bin/nvim {HOME}/notes.txt"),   # 编辑器无论路径都是高风险
    (PK, "/usr/bin/kate", "/usr/bin/kate /etc/fstab"),
    (PK, "/usr/bin/rm", "/usr/bin/rm -rf /etc/foo"),
    (PK, "/usr/bin/rm", f"/usr/bin/rm -rf {HOME}"),            # 家目录本身
    (PK, "/usr/bin/rm", f"/usr/bin/rm -rf {HOME}/../other"),   # .. 逃逸
    (PK, "/usr/bin/rm", "/usr/bin/rm relative-file"),           # 相对路径按家外处理
    (PK, "/usr/bin/dd", f"/usr/bin/dd if={HOME}/a.img of=/dev/sda"),
    (PK, "/usr/bin/chmod", "/usr/bin/chmod 4755 /usr/local/bin/x"),
    (PK, "/usr/bin/chown", f"/usr/bin/chown -R hx:hx {HOME}/ok /opt/app"),
    (PK, "/usr/bin/setcap", "/usr/bin/setcap cap_net_admin+ep /usr/bin/python3.13"),
    (PK, "/usr/bin/cp", "/usr/bin/cp x --target-directory=/etc"),
]

LOW = [
    ("org.freedesktop.NetworkManager.wifi.scan", "", ""),
    ("org.freedesktop.udisks2.filesystem-mount", "", ""),        # 可移动盘挂载
    ("org.freedesktop.login1.reboot", "", ""),
    ("org.freedesktop.packagekit.system-network-proxy-configure", "", ""),
    ("org.freedesktop.systemd1.manage-units", "", ""),           # start/stop 不算
    (PK, "/usr/bin/setcap", f"/usr/bin/setcap cap_net_admin+ep {HOME}/.local/share/app/bin/mihomo"),
    (PK, "/usr/bin/chmod", f"/usr/bin/chmod 600 {HOME}/a {HOME}/b"),
    (PK, "/usr/bin/rm", f"/usr/bin/rm -f {HOME}/tmp/x"),
    (PK, "/usr/bin/rm", "/usr/bin/rm -f ~/tmp/x"),
    (PK, "/usr/bin/some-tool", "/usr/bin/some-tool --flag"),
    ("org.kde.kcontrol.kcmclock.save", "", ""),
]


@pytest.mark.parametrize("action,program,cmd", HIGH)
def test_high(clf, action, program, cmd):
    r = clf.classify(make_req(action, program, cmd))
    assert r.high, (action, program, cmd)
    assert r.rule_id


@pytest.mark.parametrize("action,program,cmd", LOW)
def test_low(clf, action, program, cmd):
    r = clf.classify(make_req(action, program, cmd))
    assert not r.high, (action, program, cmd, r)


def test_symlink_inside_home_pointing_out(tmp_path):
    home = tmp_path / "home"
    home.mkdir()
    (home / "etc-link").symlink_to("/etc")
    clf = RiskClassifier(load_rules(), home=str(home))
    r = clf.classify(make_req(PK, "/usr/bin/rm", f"/usr/bin/rm -rf {home}/etc-link/passwd"))
    assert r.high


def test_user_rules_extend_and_disable(tmp_path):
    f = tmp_path / "rules.toml"
    f.write_text('disable = ["firmware"]\n[[rule]]\nid = "mine"\ntitle = "x"\nactions = ["org.example.*"]\n')
    clf = RiskClassifier(load_rules(f), home=HOME)
    assert not clf.classify(make_req("org.freedesktop.fwupd.update-internal")).high
    assert clf.classify(make_req("org.example.thing")).rule_id == "mine"


def test_broken_user_rules_keep_defaults(tmp_path):
    f = tmp_path / "rules.toml"
    f.write_text("this is [ not toml")
    clf = RiskClassifier(load_rules(f), home=HOME)
    assert clf.classify(make_req("org.freedesktop.fwupd.update-internal")).high


def test_bad_rule_rejected():
    with pytest.raises(ValueError):
        load_rules(default_text='[[rule]]\nid="a"\nactions=["x"]\npaths="sometimes"\n')
    with pytest.raises(ValueError):
        load_rules(default_text='[[rule]]\nid="a"\nactions=["x"]\ntypo=1\n')
