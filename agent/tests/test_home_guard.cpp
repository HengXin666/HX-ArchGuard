#include "core/home_guard.h"
#include "core/mock_guard.h"

#include <QtTest>

using namespace ag;

namespace {
const QString kFoo = QStringLiteral("/usr/bin/foo");
}

class TestHomeGuard : public QObject {
	Q_OBJECT
private slots:
	void auditModeListsOnly()
	{
		MockGuardBackend b;
		CardModel cards;
		HomeGuard g(&b, &cards);
		QCOMPARE(g.mode(), QStringLiteral("audit"));
		QCOMPARE(b.attempt(kFoo, "foo", "mkdir", ".foo"), QStringLiteral("would-deny"));
		QCOMPARE(cards.count(), 0);
		QCOMPARE(g.events().size(), 1);
		QCOMPARE(g.events().first().toMap().value("verdictText").toString(), QStringLiteral("会被拦截"));
	}

	void enforceDeniedBecomesOneCard()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt(kFoo, "foo", "mkdir", ".foo");
		b.attempt(kFoo, "foo", "mkdir", ".foo"); // the same again folds into the card
		QCOMPARE(cards.count(), 1);
		const int cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		QCOMPARE(cards.kind(cid), QStringLiteral("home"));
		QCOMPARE(cards.info(cid).value("count").toInt(), 2);
		QCOMPARE(cards.info(cid).value("sentence").toString(), QStringLiteral("foo 想在主目录创建 .foo (文件夹)"));
		QCOMPARE(g.pending().size(), 1);
	}

	void allowOnceLetsTheRetryThroughThenRemoves()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt(kFoo, "foo", "create", "x.txt");
		const int cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		cards.act(cid, "once");
		QCOMPARE(cards.count(), 0);
		QCOMPARE(b.rules.size(), 1);
		QCOMPARE(b.attempt(kFoo, "foo", "create", "x.txt"), QStringLiteral("allowed"));
		QVERIFY(b.rules.isEmpty()); // consumed by the retry
		QCOMPARE(g.onceGrants(), 0);
		QCOMPARE(b.attempt(kFoo, "foo", "create", "x.txt"), QStringLiteral("denied"));
	}

	void alwaysAndNeverAddRules()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt(kFoo, "foo", "create", ".goutputstream-ABC123");
		int cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		QCOMPARE(cards.info(cid).value("prefix").toString(), QStringLiteral(".goutputstream-*"));
		cards.act(cid, "always", QStringLiteral(".goutputstream-*"));
		QCOMPARE(b.rules.size(), 1);
		QCOMPARE(b.rules.first().pattern, QStringLiteral(".goutputstream-*"));
		QCOMPARE(g.rules().size(), 1);
		QCOMPARE(b.attempt(kFoo, "foo", "create", ".goutputstream-ZZZ999"), QStringLiteral("allowed"));

		b.attempt("/usr/bin/bad", "bad", "mkdir", ".bad");
		cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		cards.act(cid, "never");
		QCOMPARE(b.rules.last().decision, QStringLiteral("deny"));
		b.attempt("/usr/bin/bad", "bad", "mkdir", ".bad"); // explicitly denied: no new card
		QCOMPARE(cards.count(), 0);
	}

	void denyAndDismiss()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt(kFoo, "foo", "mkdir", "a");
		b.attempt(kFoo, "foo", "mkdir", "b");
		const int a = cards.data(cards.index(0), CardModel::CidRole).toInt();
		const int c2 = cards.data(cards.index(1), CardModel::CidRole).toInt();
		cards.dismiss(a); // closed, still pending
		QCOMPARE(cards.count(), 2);
		QCOMPARE(cards.visibleCount(), 1);
		cards.act(c2, "deny");
		QCOMPARE(cards.count(), 1);
		QVERIFY(b.rules.isEmpty());
		g.reshow(a);
		QCOMPARE(cards.visibleCount(), 1);
	}

	void unknownExeCannotBeRemembered()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt("?gone", "gone", "mkdir", "x");
		const int cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		cards.act(cid, "always");
		QVERIFY(b.rules.isEmpty());
		QVERIFY(!g.lastError().isEmpty());
		QCOMPARE(cards.count(), 1);
		cards.act(cid, "once"); // a temporary exact-name rule for any program
		QCOMPARE(b.rules.first().exe, QStringLiteral("*"));
	}

	void daemonGoneDropsCards()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		b.attempt(kFoo, "foo", "mkdir", "a");
		b.setAvailable(false);
		QVERIFY(!g.available());
		QCOMPARE(cards.count(), 0);
		QVERIFY(g.mode().isEmpty());
		b.setAvailable(true);
		QCOMPARE(g.mode(), QStringLiteral("enforce"));
	}

	// enforce only blocks while an agent is registered and answers each denial, or the daemon falls back to audit
	void registersAndAnswersEveryDenial()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		QCOMPARE(b.registrations, 1);
		b.attempt(kFoo, "foo", "mkdir", ".a");
		b.attempt(kFoo, "foo", "mkdir", ".a"); // folded into the open card, answered all the same
		g.addRule(kFoo, ".never", "deny");
		b.attempt(kFoo, "foo", "mkdir", ".never"); // no card: the owner already said no
		b.attempt(kFoo, "foo", "mkdir", ".a.ok");
		QCOMPARE(b.acked, (QList<quint64>{1, 2, 3, 4}));
		b.mode = "audit";
		b.attempt(kFoo, "foo", "mkdir", ".b"); // would-deny needs no answer
		QCOMPARE(b.acked.size(), 4);
		b.setAvailable(false);
		b.setAvailable(true); // daemon restarted: register again
		QCOMPARE(b.registrations, 2);
	}

	void registrationErrorIsReported()
	{
		MockGuardBackend b;
		b.failNext = "unknown method RegisterAgent";
		CardModel cards;
		HomeGuard g(&b, &cards);
		QCOMPARE(g.lastError(), QStringLiteral("unknown method RegisterAgent"));
	}

	void setModeAndRemoveRule()
	{
		MockGuardBackend b;
		CardModel cards;
		HomeGuard g(&b, &cards);
		g.addRule(kFoo, ".foo*", "allow");
		QCOMPARE(g.rules().size(), 1);
		g.removeRule(b.rules.first().id);
		QVERIFY(g.rules().isEmpty());
		b.failNext = "not authorized";
		g.setMode("enforce");
		QCOMPARE(g.lastError(), QStringLiteral("not authorized"));
		QCOMPARE(g.mode(), QStringLiteral("audit"));
	}
};

QTEST_GUILESS_MAIN(TestHomeGuard)
#include "test_home_guard.moc"
