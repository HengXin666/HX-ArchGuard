#include "core/guard_logic.h"

#include <QtTest>

using namespace ag;

class TestGuardLogic : public QObject {
	Q_OBJECT
private slots:
	void sentence()
	{
		HomeEvent e;
		e.exe = "/usr/bin/foo";
		e.name = ".foo";
		e.op = "mkdir";
		QCOMPARE(cardSentence(e), QStringLiteral("foo 想在主目录创建 .foo (文件夹)"));
		e.exe = "?foo-bin";
		e.comm = "foo";
		QCOMPARE(programLabel(e), QStringLiteral("foo"));
		QVERIFY(!exeKnown(e.exe));
		QCOMPARE(opLabel("create"), QStringLiteral("文件"));
	}

	void temporary_data()
	{
		QTest::addColumn<QString>("name");
		QTest::addColumn<QString>("prefix");
		QTest::newRow("goutput") << ".goutputstream-ABC123" << ".goutputstream-*";
		QTest::newRow("lock") << "foo.lock" << "foo.*";
		QTest::newRow("atomic") << "settings.json.tmp.4f2a9c" << "settings.json.*";
		QTest::newRow("random") << ".cache-x8Kq2Z" << ".cache-*";
		QTest::newRow("office") << ".~lock.report.odt#" << ".~lock.*";
		QTest::newRow("backup") << "notes.txt~" << "notes.txt*";
		QTest::newRow("pid-and-time") << ".claude.json.tmp.4242.1766123456789" << ".claude.json.*";
		QTest::newRow("version") << "app-2.0" << "";
		QTest::newRow("plain-dir") << "Downloads" << "";
		QTest::newRow("dotfile") << ".bashrc" << "";
		QTest::newRow("config") << ".config" << "";
		QTest::newRow("history") << ".bash_history" << "";
		QTest::newRow("errors") << ".xsession-errors" << "";
	}
	void temporary()
	{
		QFETCH(QString, name);
		QFETCH(QString, prefix);
		QCOMPARE(suggestPrefix(name), prefix);
		QCOMPARE(looksTemporary(name), !prefix.isEmpty());
	}

	void prefixAtMost32Bytes()
	{
		const QString name = QString(40, u'a') + ".tmp";
		const QString p = suggestPrefix(name);
		QVERIFY(p.endsWith(u'*'));
		QVERIFY(p.chopped(1).toUtf8().size() <= 32);
		const QString cjk = QString(20, QChar(0x6587)) + ".lock"; // 3 bytes each
		QVERIFY(suggestPrefix(cjk).chopped(1).toUtf8().size() <= 32);
	}

	void matching()
	{
		QVERIFY(patternMatches("*", "x"));
		QVERIFY(patternMatches(".foo*", ".foobar"));
		QVERIFY(!patternMatches(".foo*", ".fo"));
		QVERIFY(patternMatches("Downloads", "Downloads"));
		QVERIFY(!patternMatches("Downloads", "Downloads2"));
		const QList<GuardRule> rules{{"1", "*", "Downloads", "allow"},
									 {"2", "/usr/bin/bad", "*", "deny"},
									 {"3", "/usr/bin/foo", ".foo*", "allow"}};
		QCOMPARE(decidingRule(rules, "/usr/bin/x", "Downloads")->id, QStringLiteral("1"));
		QCOMPARE(decidingRule(rules, "/usr/bin/bad", "Downloads")->id, QStringLiteral("2")); // deny wins
		QCOMPARE(decidingRule(rules, "/usr/bin/foo", ".foo1")->id, QStringLiteral("3"));
		QVERIFY(!decidingRule(rules, "/usr/bin/foo", "other"));
	}
};

QTEST_GUILESS_MAIN(TestGuardLogic)
#include "test_guard_logic.moc"
