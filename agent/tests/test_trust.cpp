// trust.toml: what counts as the owner's own tool, and what never does
#include "core/trust.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using namespace ag;

namespace
{
const QString kPk = QStringLiteral("org.freedesktop.policykit.exec");
const QString kDns = QStringLiteral("org.freedesktop.resolve1.set-dns-servers");
} // namespace

class TestTrust : public QObject
{
	Q_OBJECT
	QTemporaryDir tmp;
	QString home;
	qint64 uid = qint64(::getuid());

	QString touch(const QString &rel)
	{
		const QString p = home + u'/' + rel;
		QDir().mkpath(QFileInfo(p).path());
		QFile f(p);
		f.open(QIODevice::WriteOnly);
		return p;
	}
	TrustSubject pkexecSubject(const QStringList &args)
	{
		TrustSubject s;
		s.action = kPk;
		s.requester = QStringLiteral("/tmp/.mount_HX-PxyAbC12/usr/bin/hx-pxy-client");
		s.requesterUid = uid;
		s.sessionActive = true;
		s.program = QStringLiteral("/usr/bin/setcap");
		s.args = args;
		return s;
	}
	QStringList bothArgs()
	{
		return {"cap_net_admin,cap_net_bind_service=+ep",
				home + "/.local/share/hx-pxy-client/bin/mihomo", "cap_net_admin=+ep",
				home + "/.local/share/hx-pxy-client/bin/hx-pxyd"};
	}
	TrustPolicy builtin()
	{
		const LoadedTrust t = loadTrust({}, QString(), home);
		if (!t.error.isEmpty())
			qWarning() << t.error;
		return TrustPolicy(t.entries);
	}

  private slots:
	void initTestCase()
	{
		home = QDir(tmp.path()).canonicalPath();
		touch(".local/share/hx-pxy-client/bin/mihomo");
		touch(".local/share/hx-pxy-client/bin/hx-pxyd");
	}

	void builtinEntriesParse()
	{
		const LoadedTrust t = loadTrust({}, QString(), home);
		QVERIFY2(t.error.isEmpty(), qPrintable(t.error));
		QVERIFY(t.entries.size() >= 3);
		for (const TrustEntry &e : t.entries)
			for (const QString &r : e.requesters)
				QVERIFY(r.startsWith('/'));
	}

	void hxPxySetcapMatches()
	{
		const TrustPolicy p = builtin();
		const TrustEntry *e = p.match(pkexecSubject(bothArgs()), uid);
		QVERIFY(e);
		QCOMPARE(e->id, QStringLiteral("hx-pxy-tun"));
		const QStringList daemonOnly{"cap_net_admin=+ep",
									 home + "/.local/share/hx-pxy-client/bin/hx-pxyd"};
		QCOMPARE(p.match(pkexecSubject(daemonOnly), uid)->id, QStringLiteral("hx-pxy-tun-daemon"));
	}

	void otherCommandsAreNotTrusted()
	{
		const TrustPolicy p = builtin();
		QStringList extra = bothArgs();
		extra << "/usr/bin/python3";
		QVERIFY(!p.match(pkexecSubject(extra), uid)); // one argument more
		QStringList other = bothArgs();
		other[1] = "/usr/bin/python3";
		QVERIFY(!p.match(pkexecSubject(other), uid)); // a system file
		TrustSubject s = pkexecSubject(bothArgs());
		s.program = "/usr/bin/chmod";
		QVERIFY(!p.match(s, uid));
		s = pkexecSubject(bothArgs());
		s.requester = "/usr/bin/bash";
		QVERIFY(!p.match(s, uid)); // a shell running the same command
		s.requester = "/tmp/.mount_HX-Pxy/x/usr/bin/hx-pxy-client";
		QVERIFY(!p.match(s, uid)); // * does not cross /
	}

	void uidSessionAndReplacedBinary()
	{
		const TrustPolicy p = builtin();
		TrustSubject s = pkexecSubject(bothArgs());
		s.requesterUid = uid + 1;
		QVERIFY(!p.match(s, uid));
		s = pkexecSubject(bothArgs());
		s.sessionActive = false;
		QVERIFY(!p.match(s, uid));
		s = pkexecSubject(bothArgs());
		s.requester += " (deleted)";
		QVERIFY(!p.match(s, uid));
		QVERIFY(!p.match(pkexecSubject(bothArgs()), -1));
	}

	void plantedSymlinkIsRefused()
	{
		const QString link = home + "/.local/share/hx-pxy-client/bin/linked";
		QVERIFY(QFile::link("/usr/bin/env", link));
		TrustEntry e{
			"t", "t", {kPk}, {"/usr/bin/x"}, "/usr/bin/setcap", {"cap_net_admin=+ep", link}};
		TrustSubject s = pkexecSubject({"cap_net_admin=+ep", link});
		s.requester = "/usr/bin/x";
		QVERIFY(!TrustPolicy({e}).match(s, uid));
		e.args[1] = home + "/.local/share/hx-pxy-client/bin/mihomo";
		s.args[1] = e.args[1];
		QVERIFY(TrustPolicy({e}).match(s, uid));
	}

	void dnsFromOwnMihomoOnly()
	{
		const TrustPolicy p = builtin();
		TrustSubject s;
		s.action = kDns;
		s.requester = home + "/.local/share/hx-pxy-client/bin/mihomo";
		s.requesterUid = uid;
		s.sessionActive = true;
		QCOMPARE(p.match(s, uid)->id, QStringLiteral("hx-pxy-dns"));
		s.requester = home + "/.local/bin/mihomo";
		QVERIFY(!p.match(s, uid));
		s.requester = home + "/.local/share/hx-pxy-client/bin/mihomo";
		s.action = "org.freedesktop.resolve1.set-hostname";
		QVERIFY(!p.match(s, uid));
		// a D-Bus entry never covers pkexec
		s.action = kDns;
		s.program = "/usr/bin/resolvectl";
		s.args = {"dns", "tun0", "1.1.1.1"};
		QVERIFY(!p.match(s, uid));
	}

	void parserRefusesBlanketTrust()
	{
		QString err;
		QVERIFY(
			!parseTrust("[[trust]]\nid = \"a\"\nactions = [\"org.freedesktop.policykit.exec\"]\n"
						"requesters = [\"/usr/bin/x\"]\n",
						home, nullptr, &err));
		QVERIFY(err.contains("pkexec"));
		QVERIFY(
			!parseTrust("[[trust]]\nid = \"a\"\nactions = [\"*\"]\nrequesters = [\"/usr/bin/x\"]\n",
						home, nullptr, &err)); // * covers pkexec and ArchGuard's own
		QVERIFY(
			!parseTrust("[[trust]]\nid = \"a\"\nactions = [\"org.x.y\"]\n", home, nullptr, &err));
		QVERIFY(err.contains("requesters"));
		QVERIFY(!parseTrust("[[trust]]\nid = \"a\"\nactions = [\"org.hx.archguard.set-mode\"]\n"
							"requesters = [\"/usr/bin/x\"]\n",
							home, nullptr, &err));
		QVERIFY(
			!parseTrust("[[trust]]\nid = \"a\"\nactions = [\"org.x.y\"]\nrequesters = [\"x\"]\n",
						home, nullptr, &err));
		QVERIFY(!parseTrust(
			"[[trust]]\nid = \"a\"\nactions = [\"org.x.y\"]\nrequesters = [\"/x\"]\nfoo = 1\n",
			home, nullptr, &err));
		auto ok = parseTrust(
			"[[trust]]\nid = \"a\"\nactions = [\"org.x.y\"]\nrequesters = [\"~/bin/t\"]\n", home);
		QVERIFY(ok);
		QCOMPARE(ok->first().requesters.first(), home + "/bin/t");
	}

	void userFileAddsAndDisables()
	{
		const QString user = home + "/trust.toml";
		QFile f(user);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("disable = [\"hx-pxy-dns\"]\n[[trust]]\nid = \"mine\"\nactions = [\"org.x.y\"]\n"
				"requesters = [\"/usr/bin/x\"]\n");
		f.close();
		const LoadedTrust t = loadTrust(user, QString(), home);
		QStringList ids;
		for (const TrustEntry &e : t.entries)
			ids << e.id;
		QVERIFY(!ids.contains("hx-pxy-dns"));
		QVERIFY(ids.contains("mine"));
		QVERIFY(ids.contains("hx-pxy-tun"));
		QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
		f.write("[[trust]]\nid = \"bad\"\nactions = "
				"[\"org.freedesktop.policykit.exec\"]\nrequesters = [\"/x\"]\n");
		f.close();
		const LoadedTrust broken = loadTrust(user, QString(), home);
		QVERIFY(!broken.userError.isEmpty());
		QVERIFY(broken.entries.size() >=
				3); // a broken user file is ignored, the built-in entries stay
	}
};

QTEST_GUILESS_MAIN(TestTrust)
#include "test_trust.moc"
