// HX-Island provider core: the Cards() JSON shape, Activate routed through the side card's own
// handler, and high-risk / password requests never approved from the island
#include "core/card_model.h"
#include "core/controller.h"
#include "core/fakes.h"
#include "core/home_guard.h"
#include "core/island_feed.h"
#include "core/mock_guard.h"
#include "core/polkit_cards.h"
#include "core/secret_store.h"
#include "helpers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

namespace {
const QString kWifi = QStringLiteral("org.freedesktop.NetworkManager.wifi.scan");
const QString kPkg = QStringLiteral("org.freedesktop.packagekit.package-install");

struct Env {
	Env(const QString &dir, std::optional<QString> stored)
		: classifier(loadRules().rules, kHome), approvals(dir + "/a.json"), bridge(&model), feed(&model)
	{
		if (stored)
			secrets.data.insert("hx", *stored);
		ControllerDeps d;
		d.classifier = &classifier;
		d.approvals = &approvals;
		d.secrets = &secrets;
		d.cards = &bridge;
		d.prompter = &bridge;
		d.pending = &bridge;
		d.scheduler = &sched;
		d.sessionFactory = sessions.factory();
		d.myUid = kUid;
		ctl = std::make_unique<Controller>(std::move(d));
		bridge.setController(ctl.get());
	}
	void begin(const AuthRequest &req)
	{
		ctl->begin(req, [this, c = req.cookie](const QString &r) { results[c] = r; });
	}
	QJsonArray cards() const
	{
		return QJsonDocument::fromJson(feed.cardsJson()).array();
	}
	static QStringList actionIds(const QJsonObject &card)
	{
		QStringList out;
		for (const auto &a : card.value("actions").toArray())
			out << a.toObject().value("id").toString();
		return out;
	}
	RiskClassifier classifier;
	ApprovalStore approvals;
	MemorySecretStore secrets;
	CardModel model;
	PolkitCards bridge;
	IslandFeed feed;
	ManualScheduler sched;
	FakeSessions sessions;
	std::unique_ptr<Controller> ctl;
	QMap<QString, QString> results;
};
} // namespace

class TestIslandFeed : public QObject {
	Q_OBJECT
	QTemporaryDir tmp;
	QString dir()
	{
		static int n = 0;
		const QString d = tmp.path() + QStringLiteral("/%1").arg(++n);
		QDir().mkpath(d);
		return d;
	}

private slots:
	void cardsJsonShape()
	{
		Env env(dir(), std::nullopt);
		QSignalSpy changed(&env.feed, &IslandFeed::changed);
		QCOMPARE(env.feed.cardsJson(), QByteArray("[]"));
		env.begin(makeReq(kWifi, "/usr/bin/nmcli", "/usr/bin/nmcli dev wifi rescan", kUid, "a"));
		QCOMPARE(changed.count(), 1);
		const QJsonArray cards = env.cards();
		QCOMPARE(cards.size(), 1);
		const QJsonObject c = cards.first().toObject();
		QVERIFY(c.value("id").toString().startsWith('c'));
		QCOMPARE(c.value("kind").toString(), QStringLiteral("approval"));
		QCOMPARE(c.value("urgency").toInt(), 2);
		QCOMPARE(c.value("title").toString(), QStringLiteral("需要授权"));
		QCOMPARE(c.value("subtitle").toString(), QStringLiteral("nmcli · msg ") + kWifi);
		QCOMPARE(c.value("value").toString(), QStringLiteral("/usr/bin/nmcli dev wifi rescan"));
		QCOMPARE(c.value("icon").toString(), QStringLiteral("shield"));
		QVERIFY(c.value("updatedAt").toInteger() > 0);
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "allow", "open"}));
		const QJsonObject allow = c.value("actions").toArray().at(1).toObject();
		QCOMPARE(allow.value("style").toString(), QStringLiteral("primary"));
		QCOMPARE(c.value("actions").toArray().at(0).toObject().value("style").toString(), QStringLiteral("danger"));
		// a change that does not alter the island card (hiding the side card) sends no Changed
		env.model.dismiss(env.model.data(env.model.index(0), CardModel::CidRole).toInt());
		QCOMPARE(changed.count(), 1);
	}

	void allowGoesThroughTheCardHandler()
	{
		CardModel model;
		IslandFeed feed(&model);
		QList<QPair<int, QString>> calls;
		const QVariantMap info{{"title", "需要授权"}, {"high", false}, {"ownIdentity", true}, {"message", "m"}};
		const int cid =
			model.add("polkit", info, [&](int c, const QString &a, const QVariant &) { calls << qMakePair(c, a); });
		QCOMPARE(feed.activate(QStringLiteral("c%1").arg(cid), "allow"), IslandFeed::Outcome::Done);
		QCOMPARE(calls, (QList<QPair<int, QString>>{{cid, "allow"}})); // what PolkitCard.qml's 允许 calls
		QCOMPARE(feed.activate(QStringLiteral("c%1").arg(cid), "always"), IslandFeed::Outcome::Ignored);
		QCOMPARE(feed.activate("c999", "allow"), IslandFeed::Outcome::Ignored);
		QCOMPARE(feed.activate("x", "allow"), IslandFeed::Outcome::Ignored);
		QCOMPARE(calls.size(), 1);
	}

	void allowWithSavedPasswordAuthorizes()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const QString id = env.cards().first().toObject().value("id").toString();
		QCOMPARE(env.feed.activate(id, "allow"), IslandFeed::Outcome::Done);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.cards().size(), 0);		 // resolved: gone from the island
		QVERIFY(env.approvals.list().isEmpty()); // the island never remembers
	}

	// the same request answered on both surfaces: exactly one decision, one PAM session, both cards gone
	void bothSurfacesResolveOnce()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const QString id = env.cards().first().toObject().value("id").toString();
		const int cid = id.mid(1).toInt();
		env.model.act(cid, "allow"); // the floating card first
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.feed.activate(id, "deny"), IslandFeed::Outcome::Ignored); // the island's late click
		QCOMPARE(env.feed.activate(id, "allow"), IslandFeed::Outcome::Ignored);
		QCOMPARE(env.results.size(), 1);
		QCOMPARE(int(env.sessions.created.size()), 1);
		QVERIFY(!env.model.contains(cid));
		QCOMPARE(env.cards().size(), 0);

		env.begin(makeReq(kWifi, {}, {}, kUid, "b"));
		const QString id2 = env.cards().first().toObject().value("id").toString();
		QCOMPARE(env.feed.activate(id2, "deny"), IslandFeed::Outcome::Done); // the island first
		env.model.act(id2.mid(1).toInt(), "allow");							  // the card's late click
		QCOMPARE(env.results.value("b"), kDenied);
		QCOMPARE(int(env.sessions.created.size()), 1); // no second session
		QCOMPARE(env.cards().size(), 0);
	}

	void idsFollowTheJson()
	{
		CardModel model;
		IslandFeed feed(&model);
		const int a = model.add("polkit", {{"title", "t"}}, {});
		model.add("info", {{"title", "i"}}, {}); // not on the island
		QCOMPARE(feed.ids(), QStringList{IslandFeed::localIdOf(a)});
		model.remove(a);
		QVERIFY(feed.ids().isEmpty());
	}

	void allowWithoutPasswordOnlyRaisesArchGuard()
	{
		Env env(dir(), std::nullopt);
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const int cid = env.model.data(env.model.index(0), CardModel::CidRole).toInt();
		env.model.dismiss(cid);
		const QString id = env.cards().first().toObject().value("id").toString();
		QCOMPARE(env.feed.activate(id, "allow"), IslandFeed::Outcome::Opened);
		QCOMPARE(env.model.kind(cid), QStringLiteral("password"));
		QVERIFY(!env.model.isHidden(cid));
		QVERIFY(!env.results.contains("a"));
		const QJsonObject c = env.cards().first().toObject();
		QCOMPARE(c.value("icon").toString(), QStringLiteral("lock"));
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "open"}));
		QCOMPARE(env.feed.activate(id, "allow"), IslandFeed::Outcome::Opened); // still no approval
		QVERIFY(env.sessions.created.empty());
		QCOMPARE(env.feed.activate(id, "deny"), IslandFeed::Outcome::Done);
		QCOMPARE(env.results.value("a"), kDenied);
		QCOMPARE(env.cards().size(), 0);
	}

	void highRiskIsNeverApproved()
	{
		Env env(dir(), QStringLiteral("pw")); // even with a saved password
		env.begin(makeReq(kPkg, {}, {}, kUid, "h"));
		const QJsonObject c = env.cards().first().toObject();
		QCOMPARE(c.value("urgency").toInt(), 3);
		QCOMPARE(c.value("title").toString(), QStringLiteral("高风险操作需要授权"));
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "open"}));
		const int cid = env.model.data(env.model.index(0), CardModel::CidRole).toInt();
		env.model.dismiss(cid);
		QCOMPARE(env.feed.activate(c.value("id").toString(), "allow"), IslandFeed::Outcome::Opened);
		QVERIFY(!env.model.isHidden(cid));
		QCOMPARE(env.model.kind(cid), QStringLiteral("polkit"));
		QVERIFY(!env.results.contains("h"));
		QVERIFY(env.sessions.created.empty());
	}

	void otherIdentityIsNeverApproved()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.begin(makeReq(kWifi, {}, {}, 0, "r")); // only root's password works
		const QJsonObject c = env.cards().first().toObject();
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "open"}));
		QCOMPARE(env.feed.activate(c.value("id").toString(), "allow"), IslandFeed::Outcome::Opened);
		QVERIFY(env.sessions.created.empty());
	}

	void homeCardAllowsOnce()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		IslandFeed feed(&cards);
		b.attempt("/usr/bin/foo", "foo", "mkdir", ".foo");
		const QJsonObject c = QJsonDocument::fromJson(feed.cardsJson()).array().first().toObject();
		QCOMPARE(c.value("title").toString(), QStringLiteral("写入主目录根"));
		QCOMPARE(c.value("subtitle").toString(), QStringLiteral("foo 想在主目录创建 .foo (文件夹)"));
		QCOMPARE(c.value("urgency").toInt(), 2);
		QCOMPARE(feed.activate(c.value("id").toString(), "allow"), IslandFeed::Outcome::Done);
		QCOMPARE(g.onceGrants(), 1);
		QCOMPARE(feed.cardsJson(), QByteArray("[]"));
	}

	// who asked (core/requester) reaches the island as its own object and leads the subtitle for
	// islands that do not read it
	void requesterReachesTheIsland()
	{
		Env env(dir(), std::nullopt);
		AuthRequest r = makeReq(kWifi, "/usr/bin/nmcli", "/usr/bin/nmcli dev wifi rescan", kUid, "w");
		r.who = {{"kind", "terminal"},
				 {"name", QStringLiteral("终端 Konsole")},
				 {"process", "zsh"},
				 {"pid", 4242},
				 {"chain", QStringLiteral("终端 Konsole › zsh › nmcli")}};
		env.begin(r);
		QJsonObject c = env.cards().first().toObject();
		QCOMPARE(c.value("subtitle").toString(), QStringLiteral("终端 Konsole · nmcli · msg ") + kWifi);
		const QJsonObject who = c.value("requester").toObject();
		QCOMPARE(who.value("name").toString(), QStringLiteral("终端 Konsole"));
		QCOMPARE(who.value("pid").toInt(), 4242);
		QCOMPARE(who.value("chain").toString(), QStringLiteral("终端 Konsole › zsh › nmcli"));
		env.feed.setIslandInput(true);
		c = env.cards().first().toObject();
		QCOMPARE(c.value("subtitle").toString(), QStringLiteral("终端 Konsole"));
		QCOMPARE(c.value("requester").toObject().value("process").toString(), QStringLiteral("zsh"));
	}

	void homeCardCarriesTheWriter()
	{
		MockGuardBackend b;
		b.mode = "enforce";
		CardModel cards;
		HomeGuard g(&b, &cards);
		g.setDescribe([](const HomeEvent &e) {
			return QVariantMap{{"name", QStringLiteral("微信")}, {"process", e.comm}, {"pid", e.pid}};
		});
		IslandFeed feed(&cards);
		b.attempt("/opt/wechat/wechat", "wechat", "mkdir", "xwechat_files");
		const QJsonObject c = QJsonDocument::fromJson(feed.cardsJson()).array().first().toObject();
		QCOMPARE(c.value("requester").toObject().value("name").toString(), QStringLiteral("微信"));
		QCOMPARE(c.value("requester").toObject().value("process").toString(), QStringLiteral("wechat"));
	}

	// an island with "input": every request answered on the island, the password typed there,
	// nothing raised
	void inputIslandApprovesEverything()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.feed.setIslandInput(true);
		AuthRequest high = makeReq(kPkg, {}, {}, kUid, "h");
		high.details.insert("requester", "/usr/bin/plasma-discover");
		env.begin(high);
		const QJsonObject c = env.cards().first().toObject();
		QCOMPARE(c.value("urgency").toInt(), 3);
		QCOMPARE(c.value("title").toString(), QStringLiteral("msg ") + kPkg);
		QVERIFY(c.value("subtitle").toString().startsWith(QStringLiteral("plasma-discover · ")));
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "allow"}));
		QCOMPARE(env.feed.activate(c.value("id").toString(), "allow"), IslandFeed::Outcome::Done);
		QCOMPARE(env.results.value("h"), kAuthorized);
		QVERIFY(env.approvals.list().isEmpty()); // still never remembered
	}

	void inputIslandTakesThePassword()
	{
		Env env(dir(), std::nullopt);
		env.feed.setIslandInput(true);
		env.begin(makeReq(kWifi, {}, {}, 0, "r")); // root's password
		const QString id = env.cards().first().toObject().value("id").toString();
		const int cid = id.mid(1).toInt();
		QCOMPARE(env.feed.activate(id, "allow"), IslandFeed::Outcome::Done);
		QCOMPARE(env.model.kind(cid), QStringLiteral("password"));
		QJsonObject c = env.cards().first().toObject();
		QCOMPARE(c.value("icon").toString(), QStringLiteral("lock"));
		QCOMPARE(c.value("input").toObject().value("secret").toBool(), true);
		QCOMPARE(c.value("input").toObject().value("identity").toString(), QStringLiteral("root"));
		QCOMPARE(Env::actionIds(c), (QStringList{"deny", "allow"}));
		QCOMPARE(env.feed.activate(id, "allow"),
				 IslandFeed::Outcome::Ignored); // the text comes with Answer
		QCOMPARE(env.feed.answer(id, "wrong"), IslandFeed::Outcome::Done);
		c = env.cards().first().toObject();
		QVERIFY(!c.value("input").toObject().value("error").toString().isEmpty());
		QCOMPARE(env.feed.answer(id, "pw"), IslandFeed::Outcome::Done);
		QCOMPARE(env.results.value("r"), kAuthorized);
		QVERIFY(!env.secrets.get("root")); // another identity's password is never kept
		QCOMPARE(env.feed.answer(id, "pw"), IslandFeed::Outcome::Ignored);
	}

	void inputIslandOwnPasswordIsRemembered()
	{
		Env env(dir(), std::nullopt);
		env.feed.setIslandInput(true);
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const QString id = env.cards().first().toObject().value("id").toString();
		env.feed.activate(id, "allow");
		QCOMPARE(env.feed.answer(id, "pw"), IslandFeed::Outcome::Done);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.secrets.get("hx").value_or(""),
				 QStringLiteral("pw")); // as the side card's switch, on
	}

	void answerNeedsInputIsland()
	{
		Env env(dir(), std::nullopt);
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const QString id = env.cards().first().toObject().value("id").toString();
		env.feed.activate(id, "allow");
		QCOMPARE(env.feed.answer(id, "pw"), IslandFeed::Outcome::Ignored);
		QVERIFY(env.sessions.created.empty());
	}

	void callerCheck()
	{
		IslandCaller c{1000, ":1.5", ":1.5", "/usr/bin/hx-island"};
		QVERIFY(islandCallerRefusal(c, 1000).isEmpty());
		c.exe = "/usr/bin/hx-island (deleted)";
		QVERIFY(islandCallerRefusal(c, 1000).isEmpty());
		QVERIFY(!islandCallerRefusal(c, 1001).isEmpty());
		QVERIFY(!islandCallerRefusal(c, -1).isEmpty());
		IslandCaller other = c;
		other.sender = ":1.9";
		QVERIFY(!islandCallerRefusal(other, 1000).isEmpty());
		other = c;
		other.islandOwner.clear();
		QVERIFY(!islandCallerRefusal(other, 1000).isEmpty());
		other = c;
		other.exe = "/usr/bin/python3";
		QVERIFY(!islandCallerRefusal(other, 1000).isEmpty());
		other.exe.clear();
		QVERIFY(!islandCallerRefusal(other, 1000).isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestIslandFeed)
#include "test_island_feed.moc"
