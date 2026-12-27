// The side cards through HX-UI-Qt's NoticeHost and the island handoff (no bus: IslandHandoff's inputs are driven
// directly): island absent -> floating at once; island present and reading Cards() -> parked; island silent for
// 300 ms -> floating; island gone -> floating; island "open" and password prompts -> floating; info cards never go
// to the island; closing and reshowing; answering removes the card everywhere
#include "core/card_model.h"
#include "core/island_feed.h"
#include "sys/island_handoff.h"
#include "ui/card_notices.h"

#include <notice/notice_host.h>

#include <QtTest>

using namespace ag;

namespace {
const QVariantMap kInfo{{"title", "需要授权"}, {"high", false}, {"ownIdentity", true}, {"message", "m"}};

struct Env {
	Env()
	{
		host.setHandoff(&island);
	}
	void islandUp()
	{
		island.setProviderUp(true);
		island.setIslandUp(true);
	}
	QString state(int cid) const
	{
		return host.stateOf(CardNotices::keyOf(cid));
	}
	CardModel model;
	hxui::NoticeHost host;
	IslandHandoff island;
	CardNotices glue{&model, &host};
	IslandFeed feed{&model};
};
} // namespace

class TestCardNotices : public QObject {
	Q_OBJECT
private slots:
	void islandAbsentFloatsAtOnce()
	{
		Env e;
		const int cid = e.model.add("polkit", kInfo, {});
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
		QVERIFY(!e.model.isParked(cid));
		QVERIFY(e.host.windowWanted());
		QCOMPARE(e.model.visibleCount(), 1);
	}

	void islandReadsItSoItIsParked()
	{
		Env e;
		e.islandUp();
		const int cid = e.model.add("polkit", kInfo, {});
		QCOMPARE(e.state(cid), QStringLiteral("offered"));
		QVERIFY(e.model.isParked(cid));
		QVERIFY(!e.host.windowWanted());
		e.island.onServed(e.feed.ids()); // the island's verified Cards() read
		QCOMPARE(e.state(cid), QStringLiteral("deferred"));
		QVERIFY(e.model.isParked(cid));
		QCOMPARE(e.model.visibleCount(), 0);
		QTest::qWait(400);
		QCOMPARE(e.state(cid), QStringLiteral("deferred")); // no timeout once acknowledged
	}

	void islandSilentFloatsAfter300ms()
	{
		Env e;
		e.islandUp();
		QCOMPARE(e.host.handoffTimeout(), 300);
		const int cid = e.model.add("polkit", kInfo, {});
		QTest::qWait(150);
		QCOMPARE(e.state(cid), QStringLiteral("offered"));
		QTRY_COMPARE_WITH_TIMEOUT(e.state(cid), QStringLiteral("shown"), 1000);
		QVERIFY(!e.model.isParked(cid));
		QVERIFY(e.host.windowWanted());
	}

	void presentedModeWaitsForPresented()
	{
		Env e;
		e.islandUp();
		e.island.setPresentedMode(true);
		const int cid = e.model.add("polkit", kInfo, {});
		e.island.onServed(e.feed.ids()); // read but not displayed (behind an interrupt, say)
		QCOMPARE(e.state(cid), QStringLiteral("offered"));
		e.island.onPresented({CardNotices::keyOf(cid)});
		QCOMPARE(e.state(cid), QStringLiteral("deferred"));
	}

	void islandGoneFloats()
	{
		Env e;
		e.islandUp();
		const int cid = e.model.add("polkit", kInfo, {});
		e.island.onServed(e.feed.ids());
		e.island.setIslandUp(false); // hx-island quit or crashed
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
		QVERIFY(!e.model.isParked(cid));
		const int next = e.model.add("polkit", kInfo, {});
		QCOMPARE(e.state(next), QStringLiteral("shown")); // no 300 ms wait while it is away
	}

	void islandOpenShowsTheCard()
	{
		Env e;
		e.islandUp();
		const int cid = e.model.add("polkit", kInfo, {});
		e.island.onServed(e.feed.ids());
		QCOMPARE(e.feed.activate(CardNotices::keyOf(cid), "open"), IslandFeed::Outcome::Opened);
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
		QVERIFY(!e.model.isParked(cid));
	}

	void passwordPromptComesForward()
	{
		Env e;
		e.islandUp();
		const int cid = e.model.add("polkit", kInfo, {});
		e.island.onServed(e.feed.ids());
		e.model.update(cid, "password", kInfo); // PAM asked for a password (possibly long after the click)
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
		QVERIFY(e.host.wantsKeyboard());
		QCOMPARE(e.model.visibleCount(), 1);
	}

	void infoCardsNeverGoToTheIsland()
	{
		Env e;
		e.islandUp();
		const int cid = e.model.add("info", {{"title", "已记住"}}, {});
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
	}

	void closeAndReshow()
	{
		Env e;
		const int cid = e.model.add("polkit", kInfo, {});
		e.model.dismiss(cid);
		QCOMPARE(e.state(cid), QStringLiteral("hidden"));
		QVERIFY(!e.host.windowWanted()); // no empty transparent window left in the corner
		e.model.reshow(cid);
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
		QVERIFY(e.host.windowWanted());
		// shown again by the controller (renotify) sets hidden = false directly
		e.model.dismiss(cid);
		e.model.setHidden(cid, false);
		QCOMPARE(e.state(cid), QStringLiteral("shown"));
	}

	void answeredCardLeavesEverywhere()
	{
		Env e;
		e.islandUp();
		int calls = 0;
		const int cid = e.model.add("polkit", kInfo, [&](int c, const QString &a, const QVariant &) {
			++calls;
			if (a == QLatin1String("allow"))
				e.model.remove(c); // what the controller does when the request ends
		});
		e.island.onServed(e.feed.ids());
		QCOMPARE(e.feed.activate(CardNotices::keyOf(cid), "allow"), IslandFeed::Outcome::Done);
		QVERIFY(!e.host.model()->contains(CardNotices::keyOf(cid)));
		e.model.act(cid, "allow"); // the floating card's late click
		QCOMPARE(calls, 1);
		QCOMPARE(e.feed.ids().size(), 0);
		QVERIFY(!e.host.windowWanted());
	}
};

QTEST_MAIN(TestCardNotices)
#include "test_card_notices.moc"
