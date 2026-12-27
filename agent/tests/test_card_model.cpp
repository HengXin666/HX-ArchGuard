// The polkit side cards end to end: controller -> PolkitCards -> CardModel -> user actions
#include "core/card_model.h"
#include "core/controller.h"
#include "core/fakes.h"
#include "core/polkit_cards.h"
#include "core/secret_store.h"
#include "helpers.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

namespace {
const QString kWifi = QStringLiteral("org.freedesktop.NetworkManager.wifi.scan");

struct Ui {
	explicit Ui(const QString &dir) : classifier(loadRules().rules, kHome), approvals(dir + "/a.json"), bridge(&model)
	{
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
	int onlyCid() const
	{
		return model.rowCount() == 1 ? model.data(model.index(0), CardModel::CidRole).toInt() : 0;
	}
	RiskClassifier classifier;
	ApprovalStore approvals;
	MemorySecretStore secrets;
	CardModel model;
	PolkitCards bridge;
	ManualScheduler sched;
	FakeSessions sessions;
	std::unique_ptr<Controller> ctl;
	QMap<QString, QString> results;
};
} // namespace

class TestCardModel : public QObject {
	Q_OBJECT
	QTemporaryDir tmp;

private slots:
	void parkedCardsLeaveTheStack()
	{
		CardModel m;
		QSignalSpy reshown(&m, &CardModel::reshowRequested);
		const int a = m.add("polkit", {}, {});
		const int b = m.add("polkit", {}, {});
		QCOMPARE(m.visibleCount(), 2);
		m.setParked(a, true);
		QVERIFY(m.isParked(a));
		QCOMPARE(m.visibleCount(), 1);
		QCOMPARE(m.data(m.index(0), CardModel::ParkedRole).toBool(), true);
		m.setHidden(b, true);
		QCOMPARE(m.visibleCount(), 0);
		m.reshow(a); // tray / island "open": asks for the card even though only parked
		QCOMPARE(reshown.count(), 1);
		m.reshowAll();
		QCOMPARE(reshown.count(), 3); // a (still parked until the host reveals it) and b
		QVERIFY(!m.isHidden(b));
		m.reshow(999);
		QCOMPARE(reshown.count(), 3);
	}

	void allowAsksPasswordInTheSameCard()
	{
		Ui ui(tmp.path());
		ui.ctl->begin(makeReq(kWifi, {}, {}, kUid, "a"), [&](const QString &r) { ui.results["a"] = r; });
		const int cid = ui.onlyCid();
		QCOMPARE(ui.model.kind(cid), QStringLiteral("polkit"));
		QVERIFY(ui.model.info(cid).value("canAlways").toBool());
		ui.model.act(cid, "allow");
		QCOMPARE(ui.onlyCid(), cid);
		QCOMPARE(ui.model.kind(cid), QStringLiteral("password"));
		ui.model.act(cid, "submit", QVariantMap{{"password", "bad"}, {"remember", true}});
		QVERIFY(ui.model.info(cid).value("prompt").toMap().value("error").toString().contains("错误"));
		ui.model.act(cid, "submit", QVariantMap{{"password", "pw"}, {"remember", true}});
		QCOMPARE(ui.results.value("a"), kAuthorized);
		QCOMPARE(ui.model.rowCount(), 0);
		QCOMPARE(ui.secrets.get("hx").value_or(""), QStringLiteral("pw"));
	}

	void closingIsNotDenying()
	{
		Ui ui(tmp.path());
		ui.ctl->begin(makeReq(kWifi, {}, {}, kUid, "b"), [&](const QString &r) { ui.results["b"] = r; });
		const int cid = ui.onlyCid();
		const QString pid = ui.model.info(cid).value("pid").toString();
		ui.model.dismiss(cid);
		QVERIFY(ui.model.isHidden(cid));
		QVERIFY(!ui.results.contains("b"));
		QCOMPARE(ui.bridge.pending().size(), 1);
		ui.bridge.reshow(pid);
		QVERIFY(!ui.model.isHidden(cid));
		ui.model.act(cid, "allow");
		ui.model.dismiss(cid); // the password card closed: still pending
		QVERIFY(!ui.results.contains("b"));
		ui.bridge.act(pid, "allow"); // from the tray: brings the password card back
		QVERIFY(!ui.model.isHidden(cid));
		ui.model.act(cid, "cancel");
		QCOMPARE(ui.results.value("b"), kDenied);
	}

	void highRiskCardHasNoAlways()
	{
		Ui ui(tmp.path());
		ui.ctl->begin(makeReq("org.freedesktop.packagekit.package-install", {}, {}, kUid, "c"),
					  [&](const QString &r) { ui.results["c"] = r; });
		const int cid = ui.onlyCid();
		QVERIFY(ui.model.info(cid).value("high").toBool());
		QVERIFY(!ui.model.info(cid).value("canAlways").toBool());
		ui.model.act(cid, "deny");
		QCOMPARE(ui.results.value("c"), kDenied);
	}
};

QTEST_GUILESS_MAIN(TestCardModel)
#include "test_card_model.moc"
