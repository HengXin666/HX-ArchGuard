// Port of the Python test_risk.py
#include "core/risk.h"
#include "helpers.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

class TestRisk : public QObject {
	Q_OBJECT
	RiskClassifier clf{loadRules().rules, kHome};

	static void cases(bool high)
	{
		QTest::addColumn<QString>("action");
		QTest::addColumn<QString>("program");
		QTest::addColumn<QString>("cmd");
		const QString h = kHome;
		QList<QStringList> rows;
		if (high) {
			rows = {
				{"org.freedesktop.packagekit.package-install", "", ""},
				{"org.freedesktop.packagekit.package-remove", "", ""},
				{"org.freedesktop.packagekit.system-update", "", ""},
				{"org.archlinux.pkexec.pacman", "/usr/bin/pacman", "/usr/bin/pacman -Syu"},
				{kPk, "/usr/bin/pacman", "/usr/bin/pacman -S foo"},
				{kPk, "/usr/bin/paru", "/usr/bin/paru -Syu"},
				{"org.freedesktop.udisks2.format", "", ""},
				{"org.freedesktop.udisks2.format-other-seat", "", ""},
				{"org.freedesktop.udisks2.modify-device", "", ""},
				{"org.freedesktop.udisks2.encrypted-unlock-system", "", ""},
				{"org.freedesktop.udisks2.filesystem-mount-system", "", ""},
				{kPk, "/usr/bin/gparted", "/usr/bin/gparted"},
				{kPk, "/usr/bin/mkfs.ext4", "/usr/bin/mkfs.ext4 /dev/sdb1"},
				{"org.freedesktop.accounts.user-administration", "", ""},
				{"org.freedesktop.accounts.change-own-password", "", ""},
				{kPk, "/usr/bin/passwd", "/usr/bin/passwd root"},
				{"org.freedesktop.systemd1.manage-unit-files", "", ""},
				{kPk, "/usr/bin/systemctl", "/usr/bin/systemctl mask sshd"},
				{"org.freedesktop.fwupd.update-internal", "", ""},
				{"org.hx.archguard.manage", "", ""},
				{"org.freedesktop.NetworkManager.settings.modify.system", "", ""},
				{"org.kde.kcontrol.kcmgrub2.save", "", ""},
				{kPk, "/usr/bin/grub-mkconfig", "/usr/bin/grub-mkconfig -o /boot/grub/grub.cfg"},
				{kPk, "/usr/bin/bash", "/usr/bin/bash"},
				{kPk, "/usr/bin/nvim", "/usr/bin/nvim " + h + "/notes.txt"},
				{kPk, "/usr/bin/kate", "/usr/bin/kate /etc/fstab"},
				{kPk, "/usr/bin/rm", "/usr/bin/rm -rf /etc/foo"},
				{kPk, "/usr/bin/rm", "/usr/bin/rm -rf " + h},
				{kPk, "/usr/bin/rm", "/usr/bin/rm -rf " + h + "/../other"},
				{kPk, "/usr/bin/rm", "/usr/bin/rm relative-file"},
				{kPk, "/usr/bin/dd", "/usr/bin/dd if=" + h + "/a.img of=/dev/sda"},
				{kPk, "/usr/bin/chmod", "/usr/bin/chmod 4755 /usr/local/bin/x"},
				{kPk, "/usr/bin/chown", "/usr/bin/chown -R hx:hx " + h + "/ok /opt/app"},
				{kPk, "/usr/bin/setcap", "/usr/bin/setcap cap_net_admin+ep /usr/bin/python3.13"},
				{kPk, "/usr/bin/cp", "/usr/bin/cp x --target-directory=/etc"},
			};
		} else {
			rows = {
				{"org.freedesktop.NetworkManager.wifi.scan", "", ""},
				{"org.freedesktop.udisks2.filesystem-mount", "", ""},
				{"org.freedesktop.login1.reboot", "", ""},
				{"org.freedesktop.packagekit.system-network-proxy-configure", "", ""},
				{"org.freedesktop.systemd1.manage-units", "", ""},
				{kPk, "/usr/bin/setcap", "/usr/bin/setcap cap_net_admin+ep " + h + "/.local/share/app/bin/mihomo"},
				{kPk, "/usr/bin/chmod", "/usr/bin/chmod 600 " + h + "/a " + h + "/b"},
				{kPk, "/usr/bin/rm", "/usr/bin/rm -f " + h + "/tmp/x"},
				{kPk, "/usr/bin/rm", "/usr/bin/rm -f ~/tmp/x"},
				{kPk, "/usr/bin/some-tool", "/usr/bin/some-tool --flag"},
				{"org.kde.kcontrol.kcmclock.save", "", ""},
			};
		}
		for (const QStringList &r : rows)
			QTest::newRow(qPrintable(r[0] + u' ' + r[2])) << r[0] << r[1] << r[2];
	}

private slots:
	void builtinParses()
	{
		const LoadedRules r = loadRules();
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(r.rules.size() >= 14);
	}

	void high_data()
	{
		cases(true);
	}
	void high()
	{
		QFETCH(QString, action);
		QFETCH(QString, program);
		QFETCH(QString, cmd);
		const Risk r = clf.classify(makeReq(action, program, cmd));
		QVERIFY(r.high);
		QVERIFY(!r.ruleId.isEmpty());
	}

	void low_data()
	{
		cases(false);
	}
	void low()
	{
		QFETCH(QString, action);
		QFETCH(QString, program);
		QFETCH(QString, cmd);
		const Risk r = clf.classify(makeReq(action, program, cmd));
		QVERIFY2(!r.high, qPrintable(r.ruleId));
	}

	void symlinkInsideHomePointingOut()
	{
		QTemporaryDir tmp;
		const QString home = tmp.path() + "/home";
		QDir().mkpath(home);
		QVERIFY(QFile::link("/etc", home + "/etc-link"));
		RiskClassifier c(loadRules().rules, home);
		QVERIFY(c.classify(makeReq(kPk, "/usr/bin/rm", "/usr/bin/rm -rf " + home + "/etc-link/passwd")).high);
	}

	void userRulesExtendAndDisable()
	{
		QTemporaryDir tmp;
		QFile f(tmp.path() + "/rules.toml");
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("disable = [\"firmware\"]\n[[rule]]\nid = \"mine\"\ntitle = \"x\"\nactions = [\"org.example.*\"]\n");
		f.close();
		RiskClassifier c(loadRules(f.fileName()).rules, kHome);
		QVERIFY(!c.classify(makeReq("org.freedesktop.fwupd.update-internal")).high);
		QCOMPARE(c.classify(makeReq("org.example.thing")).ruleId, QStringLiteral("mine"));
	}

	void brokenUserRulesKeepDefaults()
	{
		QTemporaryDir tmp;
		QFile f(tmp.path() + "/rules.toml");
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("this is [ not toml");
		f.close();
		const LoadedRules lr = loadRules(f.fileName());
		QVERIFY(!lr.userError.isEmpty());
		RiskClassifier c(lr.rules, kHome);
		QVERIFY(c.classify(makeReq("org.freedesktop.fwupd.update-internal")).high);
	}

	void badRuleRejected()
	{
		QVERIFY(!loadRules({}, "[[rule]]\nid=\"a\"\nactions=[\"x\"]\npaths=\"sometimes\"\n").ok);
		QVERIFY(!loadRules({}, "[[rule]]\nid=\"a\"\nactions=[\"x\"]\ntypo=1\n").ok);
		QVERIFY(!loadRules({}, "[[rule]]\ntitle=\"no id\"\n").ok);
	}

	void tomlSubset()
	{
		QString err;
		auto r = parseRules("# c\n[[rule]] # trailing\nid = 'lit'\nactions = [\n  \"a\", # x\n  \"b\",\n]\n"
							"operands_are_paths = true\n",
							nullptr, &err);
		QVERIFY2(r, qPrintable(err));
		QCOMPARE(r->first().id, QStringLiteral("lit"));
		QCOMPARE(r->first().actions, (QStringList{"a", "b"}));
		QVERIFY(r->first().operandsArePaths);
		QVERIFY(!parseRules("[table]\n"));
		QVERIFY(!parseRules("id = \"unterminated\n"));
	}
};

QTEST_GUILESS_MAIN(TestRisk)
#include "test_risk.moc"
