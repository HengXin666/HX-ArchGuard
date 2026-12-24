// Port of the Python test_approvals.py (the store part)
#include "core/approvals.h"
#include "helpers.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

using namespace ag;

class TestApprovals : public QObject {
	Q_OBJECT
	QTemporaryDir tmp;
	int n = 0;
	QString path()
	{
		return tmp.path() + QStringLiteral("/%1/a.json").arg(++n);
	}

private slots:
	void matchSameProgramAndCmdline()
	{
		ApprovalStore s(path());
		s.add(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --x 1"));
		QVERIFY(s.find(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --x 1", kUid, "other")));
		QVERIFY(!s.find(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --x 2")));
		QVERIFY(!s.find(makeReq(kPk, "/usr/bin/other", "/usr/bin/tool --x 1")));
		QVERIFY(!s.find(makeReq("org.other", "/usr/bin/tool", "/usr/bin/tool --x 1")));
	}

	void targetUserIsPartOfKey()
	{
		ApprovalStore s(path());
		s.add(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool", kUid, "c", "root"));
		QVERIFY(!s.find(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool", kUid, "c", "nobody")));
	}

	void matchActionOnlyWithoutProgram()
	{
		ApprovalStore s(path());
		s.add(makeReq("org.freedesktop.NetworkManager.wifi.scan"));
		QVERIFY(s.find(makeReq("org.freedesktop.NetworkManager.wifi.scan", {}, {}, kUid, "z")));
		QVERIFY(!s.find(makeReq("org.freedesktop.NetworkManager.wifi.share")));
	}

	void callerIsPartOfKeyWithoutProgram()
	{
		ApprovalStore s(path());
		AuthRequest a = makeReq("org.x.y");
		a.details.insert("caller", "/usr/bin/discover");
		s.add(a);
		AuthRequest b = makeReq("org.x.y");
		b.details.insert("caller", "/usr/bin/other");
		QVERIFY(s.find(a) && !s.find(b));
	}

	void hashMatchesPythonAgent()
	{
		// sha256("/usr/bin/tool a\0user=root"), the key the Python agent stored
		QCOMPARE(cmdlineHash("/usr/bin/tool a", "root"),
				 QStringLiteral("c0b2b9ff723a7d6ba447b294afc91e8a4a2f9e45e635bc6ee340cc1615a9c2c4"));
		QCOMPARE(cmdlineHash("", "").size(), 64);
	}

	void persistNoPlainCmdlineAndMode()
	{
		const QString p = path();
		ApprovalStore s(p);
		s.add(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --token SECRET123"));
		QFile f(p);
		QVERIFY(f.open(QIODevice::ReadOnly));
		const QByteArray text = f.readAll();
		QVERIFY(!text.contains("SECRET123"));
		struct stat st{};
		QCOMPARE(::stat(QFile::encodeName(p).constData(), &st), 0);
		QCOMPARE(int(st.st_mode & 0777), 0600);
		const QJsonObject o = QJsonDocument::fromJson(text).object();
		QCOMPARE(o.value("version").toInt(), 1);
		QCOMPARE(o.value("approvals").toArray().size(), 1);
		QVERIFY(ApprovalStore(p).find(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --token SECRET123")));
	}

	void readsPythonFile()
	{
		const QString p = path();
		QDir().mkpath(QFileInfo(p).absolutePath());
		QFile f(p);
		QVERIFY(f.open(QIODevice::WriteOnly));
		const AuthRequest r = makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool a");
		f.write(QStringLiteral("{\"version\": 1, \"approvals\": [{\"id\": \"ab12cd34\", \"action\": \"%1\", "
							   "\"program\": \"/usr/bin/tool\", \"cmdline_sha256\": \"%2\", "
							   "\"created\": 1700000000.5, \"last_used\": 0.0, \"uses\": 0}]}\n")
					.arg(kPk, cmdlineHash("/usr/bin/tool a", ""))
					.toUtf8());
		f.close();
		ApprovalStore s(p);
		QCOMPARE(s.find(r).value().id, QStringLiteral("ab12cd34"));
	}

	void addIsIdempotentRevokeClear()
	{
		ApprovalStore s(path());
		const Approval a = s.add(makeReq("x.a"));
		QCOMPARE(s.add(makeReq("x.a")).id, a.id);
		s.add(makeReq("x.b"));
		QVERIFY(s.revoke(a.id));
		QVERIFY(!s.revoke(a.id));
		QCOMPARE(s.list().size(), 1);
		QCOMPARE(s.clear(), 1);
		QVERIFY(s.list().isEmpty());
	}

	void corruptFileIsIgnoredNotOverwritten()
	{
		const QString p = path();
		QDir().mkpath(QFileInfo(p).absolutePath());
		QFile f(p);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("{nope");
		f.close();
		ApprovalStore s(p);
		QVERIFY(s.list().isEmpty());
		QVERIFY(f.open(QIODevice::ReadOnly));
		QCOMPARE(f.readAll(), QByteArray("{nope"));
	}

	void touchUpdatesUsage()
	{
		const QString p = path();
		ApprovalStore s(p, [] { return 100.0; });
		const Approval a = s.add(makeReq("x.a"));
		s.touch(a.id);
		QCOMPARE(ApprovalStore(p).list().first().uses, 1);
		QCOMPARE(ApprovalStore(p).list().first().lastUsed, 100.0);
	}
};

QTEST_GUILESS_MAIN(TestApprovals)
#include "test_approvals.moc"
