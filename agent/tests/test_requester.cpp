// Who asked: the owner above the requesting process, read from a fake /proc and fake XDG dirs
#include "core/requester.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

namespace {

struct Proc {
	qint64 pid, ppid;
	QString comm, exe;
	QStringList argv;
	QString cgroup = QStringLiteral("/user.slice/user-1000.slice/session-2.scope");
	qint64 uid = 1000;
	QByteArray environ;
	QString cwd;
};

class Fixture {
public:
	Fixture()
	{
		proc = tmp.path() + QStringLiteral("/proc");
		data = tmp.path() + QStringLiteral("/share");
		units = tmp.path() + QStringLiteral("/units");
		bin = tmp.path() + QStringLiteral("/bin");
		for (const QString &d : {proc, data + QStringLiteral("/applications"), units, bin,
								 data + QStringLiteral("/icons/hicolor/scalable/apps")})
			QDir().mkpath(d);
		add({1, 0, QStringLiteral("systemd"), QStringLiteral("/usr/lib/systemd/systemd"), {}});
		add({50, 1, QStringLiteral("systemd"), QStringLiteral("/usr/lib/systemd/systemd"), {}});
	}
	QString tool(const QString &name)
	{
		const QString p = bin + u'/' + name;
		write(p, "#!/bin/sh\n");
		return p;
	}
	void add(const Proc &p)
	{
		const QString d = proc + u'/' + QString::number(p.pid);
		QDir().mkpath(d);
		write(d + QStringLiteral("/status"),
			  QStringLiteral("Name:\t%1\nPPid:\t%2\nUid:\t%3\t%3\t%3\t%3\n").arg(p.comm).arg(p.ppid).arg(p.uid).toUtf8());
		write(d + QStringLiteral("/comm"), p.comm.toUtf8() + '\n');
		QFile::link(p.exe, d + QStringLiteral("/exe"));
		if (!p.cwd.isEmpty())
			QFile::link(p.cwd, d + QStringLiteral("/cwd"));
		QByteArray argv;
		for (const QString &a : p.argv)
			argv += a.toUtf8() + '\0';
		write(d + QStringLiteral("/cmdline"), argv);
		write(d + QStringLiteral("/cgroup"), "0::" + p.cgroup.toUtf8() + '\n');
		write(d + QStringLiteral("/environ"), p.environ);
	}
	void desktop(const QString &id, const QString &body)
	{
		write(data + QStringLiteral("/applications/") + id + QStringLiteral(".desktop"),
			  ("[Desktop Entry]\nType=Application\n" + body).toUtf8());
	}
	Requester describe(qint64 pid, const QString &locale = QStringLiteral("zh_CN"), const QString &target = {},
					   const QString &cmd = {}, const QString &exe = {}, const QString &comm = {},
					   const QStringList &volatileDirs = {})
	{
		AppIndex apps({{data}, {units}, locale});
		RequesterResolver r(&apps, proc);
		r.setVolatileDirs(volatileDirs); // the fixture itself lives in /tmp
		return r.describe(pid, target, cmd, exe, comm);
	}
	static void write(const QString &path, const QByteArray &bytes)
	{
		QFile f(path);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(bytes);
	}

	QTemporaryDir tmp;
	QString proc, data, units, bin;
};

QStringList labels(const Requester &r)
{
	QStringList out;
	for (const ChainLink &l : r.chain)
		out << l.label;
	return out;
}

} // namespace

class TestRequester : public QObject {
	Q_OBJECT
private slots:
	// Konsole › zsh › hxoa › pkexec mkdir: the agent asked, from a terminal
	void agentInATerminalRunsPkexec()
	{
		Fixture f;
		const QString konsole = f.tool("konsole"), hxoa = f.tool("hxoa");
		f.desktop("org.kde.konsole", "Name=Konsole\nName[zh_CN]=Konsole 终端\nExec=" + konsole +
										 "\nIcon=utilities-terminal\nCategories=Qt;KDE;System;TerminalEmulator;\n");
		Fixture::write(f.data + "/icons/hicolor/scalable/apps/utilities-terminal.svg", "<svg/>");
		f.add({100, 50, "konsole", konsole, {konsole}});
		f.add({101, 100, "zsh", "/usr/bin/zsh", {"-zsh"}});
		f.add({102, 101, "hxoa", hxoa, {"hxoa", "exec", "mkdir -p /etc/foo"}, {}, 1000, {}, "/home/hx/code"});
		f.add({103, 102, "pkexec", "/usr/bin/pkexec", {"pkexec", "mkdir", "-p", "/etc/foo"}});
		const Requester r = f.describe(103, "zh_CN", "/usr/bin/mkdir", "/usr/bin/mkdir -p /etc/foo");
		QCOMPARE(r.kind, QStringLiteral("agent"));
		QCOMPARE(r.name, QStringLiteral("hxoa"));
		QCOMPARE(r.process, QStringLiteral("hxoa"));
		QCOMPARE(r.pid, 102);
		QCOMPARE(labels(r), (QStringList{"Konsole 终端", "zsh", "hxoa", "pkexec", "mkdir"}));
		QCOMPARE(r.chain.last().pid, 0);
		QCOMPARE(r.chain.at(2).cwd, QStringLiteral("/home/hx/code"));
		QCOMPARE(r.chain.at(2).cmd, QStringLiteral("hxoa exec 'mkdir -p /etc/foo'"));
		const QVariantMap m = r.toMap();
		QCOMPARE(m.value("chain").toString(), QStringLiteral("Konsole 终端 › zsh › hxoa › pkexec › mkdir"));
		QCOMPARE(m.value("nodes").toList().size(), 5);
		QVERIFY(!m.contains("unverified"));
	}

	// a shell straight in the terminal: the terminal is who asked, the shell its process
	void terminalShell()
	{
		Fixture f;
		const QString konsole = f.tool("konsole");
		f.desktop("org.kde.konsole", "Name=Konsole\nExec=" + konsole + "\nCategories=TerminalEmulator;\n");
		f.add({100, 50, "konsole", konsole, {konsole}});
		f.add({101, 100, "bash", "/usr/bin/bash", {"bash"}});
		f.add({102, 101, "pkexec", "/usr/bin/pkexec", {"pkexec", "true"}});
		const Requester r = f.describe(102, "en_US");
		QCOMPARE(r.kind, QStringLiteral("terminal"));
		QCOMPARE(r.name, QStringLiteral("终端 Konsole"));
		QCOMPARE(r.process, QStringLiteral("bash"));
		QCOMPARE(r.id, QStringLiteral("org.kde.konsole"));
	}

	void chineseNameFollowsTheLocale()
	{
		Fixture f;
		const QString wechat = f.tool("wechat");
		f.desktop("com.tencent.wechat", "Name=WeChat\nName[zh_CN]=微信\nName[zh_TW]=微信 (繁)\nExec=" + wechat +
											" %U\nIcon=wechat\n");
		Fixture::write(f.data + "/icons/hicolor/scalable/apps/wechat.svg", "<svg/>");
		f.add({300, 50, "wechat", wechat, {wechat}});
		Requester r = f.describe(300);
		QCOMPARE(r.kind, QStringLiteral("app"));
		QCOMPARE(r.name, QStringLiteral("微信"));
		QCOMPARE(r.id, QStringLiteral("com.tencent.wechat"));
		QVERIFY(r.icon.endsWith("/wechat.svg"));
		QVERIFY(r.toMap().value("icon").toString().startsWith("file:///"));
		QVERIFY(!r.toMap().contains("chain")); // one process: no chain to show
		QCOMPARE(f.describe(300, "zh").name, QStringLiteral("微信"));
		QCOMPARE(f.describe(300, "zh_SG").name, QStringLiteral("微信"));
		QCOMPARE(f.describe(300, "zh_TW").name, QStringLiteral("微信 (繁)"));
		QCOMPARE(f.describe(300, "en_US").name, QStringLiteral("WeChat"));
	}

	// $APPIMAGE and /tmp/.mount_* say whatever the program wants: shown, marked unverified
	void appImageIsUnverified()
	{
		Fixture f;
		const QString image = f.tool("Spark-x86_64.AppImage");
		f.desktop("appimagekit-spark", "Name=Spark Store\nName[zh_CN]=星火应用商店\nExec=" + image + "\n");
		f.add({400, 50, "spark-store", "/tmp/.mount_SparkAbc/usr/bin/spark-store", {"spark-store"}, {}, 1000,
			   "APPIMAGE=" + image.toUtf8() + '\0'});
		const Requester r = f.describe(400);
		QCOMPARE(r.name, QStringLiteral("星火应用商店"));
		QCOMPARE(r.id, QStringLiteral("Spark-x86_64.AppImage"));
		QCOMPARE(r.trust, Requester::Trust::Unverified);
		QCOMPARE(r.toMap().value("unverified").toBool(), true);
		QVERIFY(!r.toMap().value("trustNote").toString().isEmpty());
	}

	void deletedBinaryIsUnverified()
	{
		Fixture f;
		const QString app = f.tool("tool");
		f.desktop("tool", "Name=Tool\nExec=" + app + "\n");
		f.add({410, 50, "tool", app + " (deleted)", {"tool"}});
		const Requester r = f.describe(410);
		QCOMPARE(r.name, QStringLiteral("Tool"));
		QCOMPARE(r.trust, Requester::Trust::Unverified);
	}

	void tempDirIsUnverified()
	{
		Fixture f;
		const QString app = f.tool("wechat");
		f.desktop("wechat", "Name=微信\nExec=" + app + "\n");
		f.add({420, 50, "wechat", app, {app}});
		QVERIFY(f.describe(420).trust != Requester::Trust::Unverified); // System when CI runs as root
		const Requester r = f.describe(420, "zh_CN", {}, {}, {}, {}, {f.bin + u'/'});
		QCOMPARE(r.name, QStringLiteral("微信"));
		QCOMPARE(r.trust, Requester::Trust::Unverified);
	}

	void longChainIsElidedButKeptWhole()
	{
		Fixture f;
		const QString konsole = f.tool("konsole");
		f.desktop("org.kde.konsole", "Name=Konsole\nExec=" + konsole + "\nCategories=TerminalEmulator;\n");
		f.add({100, 50, "konsole", konsole, {konsole}});
		const QStringList comms{"zsh", "tmux: server", "zsh", "make", "sh", "python3", "sh", "pkexec"};
		for (int i = 0; i < comms.size(); ++i)
			f.add({101 + i, 100 + i, comms.at(i), "/usr/bin/x", {comms.at(i)}});
		const Requester r = f.describe(101 + comms.size() - 1, "zh_CN", "/usr/bin/setcap", "/usr/bin/setcap x /f");
		QCOMPARE(r.chain.size(), 10);
		const QVariantMap m = r.toMap();
		QCOMPARE(m.value("chain").toString(), QStringLiteral("终端 Konsole › zsh › … › pkexec › setcap"));
		QCOMPARE(m.value("nodes").toList().size(), 10);
	}

	void systemdUserUnit()
	{
		Fixture f;
		const QString daemon = f.tool("hx-tokeid");
		Fixture::write(f.units + "/hx-tokeid.service", "[Unit]\nDescription=HX-Tokei 计时守护进程\n");
		const QString cg = "/user.slice/user-1000.slice/user@1000.service/app.slice/hx-tokeid.service";
		f.add({500, 50, "hx-tokeid", daemon, {daemon, "daemon"}, cg});
		f.add({501, 500, "sh", "/usr/bin/sh", {"sh", "-c", "pkexec true"}, cg});
		const Requester r = f.describe(501);
		QCOMPARE(r.kind, QStringLiteral("unit"));
		QCOMPARE(r.name, QStringLiteral("HX-Tokei 计时守护进程"));
		QCOMPARE(r.id, QStringLiteral("hx-tokeid.service"));
		QCOMPARE(r.process, QStringLiteral("hx-tokeid"));
		QCOMPARE(r.pid, 500);
	}

	// another user's process ends the chain: nothing of theirs is read or shown
	void otherUserEndsTheChain()
	{
		Fixture f;
		f.add({600, 50, "sudo", "/usr/bin/sudo", {"sudo"}, {}, 0});
		f.add({601, 600, "mkdir", "/usr/bin/mkdir", {"mkdir", "/x"}});
		const Requester r = f.describe(601);
		QCOMPARE(r.chain.size(), 1);
		QCOMPARE(r.process, QStringLiteral("mkdir"));
		QVERIFY(r.name.isEmpty());
	}

	// the writer already exited, or its pid now runs something else: what the event said, no chain
	void goneOrReusedPid()
	{
		Fixture f;
		f.add({700, 50, "bash", "/usr/bin/bash", {"bash"}});
		Requester r = f.describe(700, "zh_CN", {}, {}, "/usr/bin/mkdir", "mkdir");
		QCOMPARE(r.process, QStringLiteral("mkdir"));
		QCOMPARE(r.pid, 700);
		QCOMPARE(r.chain.size(), 1);
		r = f.describe(999, "zh_CN", {}, {}, "/usr/bin/mkdir", "mkdir");
		QCOMPARE(r.process, QStringLiteral("mkdir"));
		QVERIFY(!r.toMap().contains("chain"));
		QVERIFY(f.describe(998).toMap().isEmpty());
	}

	void agentRunAsAScript()
	{
		Fixture f;
		f.add({800, 50, "node", "/usr/bin/node", {"node", "/home/hx/.local/lib/node_modules/.bin/claude"}});
		f.add({801, 800, "pkexec", "/usr/bin/pkexec", {"pkexec", "true"}});
		QCOMPARE(f.describe(801).name, QStringLiteral("Claude Code"));
	}

	void cgroupNames()
	{
		QCOMPARE(cgroupAppId("app-org.kde.konsole-12345.scope"), QStringLiteral("org.kde.konsole"));
		QCOMPARE(cgroupAppId("app-org.kde.dolphin@0b9a1.service"), QStringLiteral("org.kde.dolphin"));
		QCOMPARE(cgroupAppId("app-gnome-org.gnome.Terminal-4.scope"), QStringLiteral("org.gnome.Terminal"));
		QCOMPARE(cgroupAppId("app-flatpak-com.qq.QQ-77.scope"), QStringLiteral("com.qq.QQ"));
		QCOMPARE(cgroupAppId("app-my\\x2dtool@1.service"), QStringLiteral("my-tool"));
		QCOMPARE(cgroupFlatpakId("app-flatpak-com.qq.QQ-77.scope"), QStringLiteral("com.qq.QQ"));
		QCOMPARE(cgroupSnapName("snap.firefox.firefox-1a2b.scope"), QStringLiteral("firefox"));
		QCOMPARE(cgroupUnit("hx-tokeid.service"), QStringLiteral("hx-tokeid.service"));
		QVERIFY(cgroupUnit("app-org.kde.dolphin@1.service").isEmpty());
		QVERIFY(cgroupAppId("session-2.scope").isEmpty());
	}

	void displayTextEscapes()
	{
		QCOMPARE(displayText("a\x1b[31mb\nc", 50), QStringLiteral("a\\x1b[31mb\\x0ac"));
		QCOMPARE(displayText(QStringLiteral("\u202Eexe.txt"), 50), QStringLiteral("<U+202E>exe.txt"));
		QCOMPARE(displayText(QStringLiteral("a\u200Bb"), 50), QStringLiteral("a<U+200B>b"));
		QCOMPARE(displayText("  x \t  y  ", 50), QStringLiteral("x y"));
		const QString longName = displayText(QString(100, u'长'), 21);
		QCOMPARE(longName.size(), 21);
		QCOMPARE(longName.at(10), QChar(u'…'));
		QCOMPARE(displayText(QStringLiteral("😀😀😀😀"), 3), QStringLiteral("😀…😀"));
	}

	// a desktop name with control and bidi characters comes out escaped
	void namesAreSanitized()
	{
		Fixture f;
		const QString app = f.tool("evil");
		f.desktop("evil", "Name=Good\x1b[2J\xe2\x80\xae" "App\nExec=" + app + "\n");
		f.add({900, 50, "evil", app, {app}});
		QCOMPARE(f.describe(900).toMap().value("name").toString(), QStringLiteral("Good\\x1b[2J<U+202E>App"));
	}
};

QTEST_GUILESS_MAIN(TestRequester)
#include "test_requester.moc"
