// Port of the Python test_procinfo.py plus shell quoting
#include "core/procinfo.h"
#include "core/shlex.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

class TestProcinfo : public QObject {
	Q_OBJECT
	static void proc(const QString &root, int pid, const QList<QByteArray> &argv)
	{
		const QString d = root + u'/' + QString::number(pid);
		QDir().mkpath(d);
		QFile f(d + "/cmdline");
		QVERIFY(f.open(QIODevice::WriteOnly));
		for (const QByteArray &a : argv)
			f.write(a + '\0');
	}

private slots:
	void parsePkexecUserAndArgs()
	{
		const Details r = parsePkexec({"/usr/bin/pkexec", "--user", "alice", "/usr/bin/true", "x y"});
		QCOMPARE(r, (Details{{"program", "/usr/bin/true"},
							 {"command_line", "/usr/bin/true 'x y'"},
							 {"user", "alice"}}));
	}

	void parsePkexecDefaultRootAndFlags()
	{
		const Details r = parsePkexec({"pkexec", "--disable-internal-agent", "/usr/bin/setcap", "cap=ep", "/f"});
		QCOMPARE(r.value("user"), QStringLiteral("root"));
		QCOMPARE(r.value("program"), QStringLiteral("/usr/bin/setcap"));
	}

	void notPkexec()
	{
		QVERIFY(parsePkexec({"/usr/bin/systemctl", "start", "x"}).isEmpty());
	}

	void enrichFromSubject()
	{
		QTemporaryDir tmp;
		proc(tmp.path(), 42, {"pkexec", "/usr/bin/true"});
		const Details d = enrichDetails({{"polkit.subject-pid", "42"}, {"polkit.caller-pid", "42"}}, tmp.path());
		QCOMPARE(d.value("program"), QStringLiteral("/usr/bin/true"));
		QCOMPARE(d.value("user"), QStringLiteral("root"));
	}

	void enrichCallerForOtherActions()
	{
		QTemporaryDir tmp;
		proc(tmp.path(), 7, {"/usr/bin/plasma-discover"});
		const Details d = enrichDetails({{"polkit.subject-pid", "7"}, {"polkit.caller-pid", "7"}}, tmp.path());
		QVERIFY(!d.contains("program"));
		QCOMPARE(d.value("caller"), QStringLiteral("/usr/bin/plasma-discover"));
	}

	void requesterIsTheSubjectOrPkexecsParent()
	{
		QTemporaryDir tmp;
		const auto status = [&](int pid, int ppid, int uid) {
			QFile f(tmp.path() + QStringLiteral("/%1/status").arg(pid));
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write(QStringLiteral("Name:\tx\nPPid:\t%1\nUid:\t%2\t%2\t%2\t%2\n")
						.arg(ppid)
						.arg(uid)
						.toUtf8());
		};
		proc(tmp.path(), 50, {"/opt/client"});
		status(50, 1, 1000);
		QVERIFY(QFile::link("/opt/client", tmp.path() + "/50/exe"));
		proc(tmp.path(), 51, {"pkexec", "/usr/bin/true"});
		status(51, 50, 0);
		// pkexec: subject = its parent, caller = pkexec
		Details d =
			enrichDetails({{"polkit.subject-pid", "50"}, {"polkit.caller-pid", "51"}}, tmp.path());
		QCOMPARE(d.value("requester"), QStringLiteral("/opt/client"));
		QCOMPARE(d.value("requester-uid"), QStringLiteral("1000"));
		QCOMPARE(d.value("program"), QStringLiteral("/usr/bin/true"));
		// the subject is pkexec itself: one up
		d = enrichDetails({{"polkit.subject-pid", "51"}, {"polkit.caller-pid", "51"}}, tmp.path());
		QCOMPARE(d.value("requester"), QStringLiteral("/opt/client"));
		QCOMPARE(readStatusField("51", "PPid", tmp.path()), 50);
		QCOMPARE(readStatusField("99", "Uid", tmp.path()), -1);
	}

	void processesAlive()
	{
		QTemporaryDir tmp;
		proc(tmp.path(), 7, {"x"});
		QVERIFY(requestProcessesAlive({{"polkit.subject-pid", "7"}}, tmp.path()));
		QVERIFY(!requestProcessesAlive({{"polkit.subject-pid", "8"}}, tmp.path()));
	}

	void shlexLikePython()
	{
		QCOMPARE(shlexQuote(""), QStringLiteral("''"));
		QCOMPARE(shlexQuote("a-b_c.d/e:f,g=h+%@"), QStringLiteral("a-b_c.d/e:f,g=h+%@"));
		QCOMPARE(shlexQuote("it's"), QStringLiteral("'it'\"'\"'s'"));
		QCOMPARE(shlexSplit("a 'b c' \"d \\\" e\" f\\ g").value(), (QStringList{"a", "b c", "d \" e", "f g"}));
		QCOMPARE(shlexSplit("x ''").value(), (QStringList{"x", ""}));
		QVERIFY(!shlexSplit("'open"));
		QVERIFY(!shlexSplit("trailing\\"));
		const QStringList args{"/usr/bin/tool", "a b", "it's", "--k=v"};
		QCOMPARE(shlexSplit(shlexJoin(args)).value(), args);
	}
};

QTEST_GUILESS_MAIN(TestProcinfo)
#include "test_procinfo.moc"
