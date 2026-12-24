// Port of the Python test_controller.py
#include "core/controller.h"
#include "core/fakes.h"
#include "core/secret_store.h"
#include "helpers.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

namespace {

const QString kWifi = QStringLiteral("org.freedesktop.NetworkManager.wifi.scan");
const QString kPkg = QStringLiteral("org.freedesktop.packagekit.package-install");

struct Env {
	explicit Env(const QString &dir, std::optional<QString> stored = std::nullopt)
		: classifier(loadRules().rules, kHome), approvals(dir + QStringLiteral("/approvals.json"))
	{
		if (stored)
			secrets.data.insert(QStringLiteral("hx"), *stored);
		ControllerDeps d;
		d.classifier = &classifier;
		d.approvals = &approvals;
		d.secrets = &secrets;
		d.cards = &cards;
		d.prompter = &prompter;
		d.pending = &pending;
		d.scheduler = &sched;
		d.sessionFactory = sessions.factory();
		d.myUid = kUid;
		ctl = std::make_unique<Controller>(std::move(d));
	}

	QString begin(const AuthRequest &req)
	{
		const QString cookie = req.cookie;
		ctl->begin(req, [this, cookie](const QString &r) { results.insert(cookie, r); });
		return req.shortId();
	}

	int onlyCard()
	{
		if (cards.shown.size() != 1)
			qWarning() << "cards shown:" << cards.shown.size();
		return cards.shown.isEmpty() ? 0 : cards.shown.firstKey();
	}

	RiskClassifier classifier;
	ApprovalStore approvals;
	MemorySecretStore secrets;
	RecordingCards cards;
	ScriptedPrompter prompter;
	RecordingPending pending;
	ManualScheduler sched;
	FakeSessions sessions;
	std::unique_ptr<Controller> ctl;
	QMap<QString, QString> results;
};

} // namespace

class TestController : public QObject {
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
	void firstTimePasswordOnceThenSingleClick()
	{
		Env env(dir());
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const int card = env.onlyCard();
		QCOMPARE(env.cards.shown.value(card).actions, (QStringList{kAllow, kDeny, kAlways}));
		env.ctl->onCardAction(card, kAllow);
		QVERIFY(env.prompter.asks.contains(pid));
		QVERIFY(env.prompter.asks.value(pid).first.canRemember);
		env.prompter.answer(pid, QStringLiteral("pw"), true);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.secrets.get("hx").value_or(""), QStringLiteral("pw"));
		QVERIFY(env.cards.shown.isEmpty());
		const QString pid2 = env.begin(makeReq("org.freedesktop.login1.reboot", {}, {}, kUid, "b"));
		env.ctl->onCardAction(env.onlyCard(), kAllow);
		QVERIFY(!env.prompter.asks.contains(pid2));
		QCOMPARE(env.results.value("b"), kAuthorized);
		QCOMPARE(env.sessions.created.back()->responses, QStringList{"pw"});
	}

	void rememberFalseDoesNotStore()
	{
		Env env(dir());
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		env.prompter.answer(pid, QStringLiteral("pw"), false);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QVERIFY(!env.secrets.get("hx"));
	}

	void alwaysThenIdenticalIsSilent()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool a", kUid, "a"));
		env.ctl->onAction(pid, kAlways);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.approvals.list().size(), 1);
		const auto before = env.cards.history.size();
		env.begin(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool a", kUid, "b"));
		QCOMPARE(env.results.value("b"), kAuthorized);
		QCOMPARE(env.cards.history.size(), before);
		QVERIFY(env.prompter.asks.isEmpty());
		env.begin(makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool b", kUid, "c"));
		QVERIFY(!env.results.contains("c"));
		QCOMPARE(env.cards.shown.size(), 1);
	}

	void approvedButNoPasswordFallsBackToCard()
	{
		Env env(dir());
		env.approvals.add(makeReq(kWifi));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		QVERIFY(!env.results.contains("a"));
		QVERIFY(!env.cards.shown.isEmpty());
		env.ctl->onAction(pid, kAllow);
		QVERIFY(env.prompter.asks.contains(pid));
	}

	void highRiskNeverRememberedOrSilent()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kPkg, {}, {}, kUid, "a"));
		const RequestView v = env.cards.shown.value(env.onlyCard());
		QVERIFY(v.high);
		QCOMPARE(v.actions, (QStringList{kAllow, kDeny}));
		env.ctl->onAction(pid, kAlways);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QVERIFY(env.approvals.list().isEmpty());
		env.approvals.add(makeReq(kPkg)); // even a hand-written entry must not skip the click
		env.begin(makeReq(kPkg, {}, {}, kUid, "b"));
		QVERIFY(!env.results.contains("b"));
		QCOMPARE(env.cards.shown.size(), 1);
	}

	void wrongStoredPasswordIsDroppedAndCardShown()
	{
		Env env(dir(), QStringLiteral("old"));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		QVERIFY(!env.secrets.get("hx"));
		QVERIFY(env.prompter.asks.value(pid).first.error.contains(QStringLiteral("无效")));
		env.prompter.answer(pid, QStringLiteral("pw"));
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.secrets.get("hx").value_or(""), QStringLiteral("pw"));
	}

	void silentWithStalePasswordAsksCard()
	{
		Env env(dir(), QStringLiteral("old"));
		env.approvals.add(makeReq(kWifi));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		QVERIFY(env.prompter.asks.contains(pid));
		QVERIFY(!env.secrets.get("hx"));
		env.prompter.answer(pid, QStringLiteral("pw"));
		QCOMPARE(env.results.value("a"), kAuthorized);
	}

	void threeWrongCardAttemptsFail()
	{
		Env env(dir());
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		for (int i = 0; i < 2; ++i) {
			env.prompter.answer(pid, QStringLiteral("bad"));
			QVERIFY(env.prompter.asks.value(pid).first.error.contains(QStringLiteral("错误")));
		}
		env.prompter.answer(pid, QStringLiteral("bad"));
		QCOMPARE(env.results.value("a"), kFailed);
		QVERIFY(!env.secrets.get("hx"));
	}

	void otherIdentityUsesCardAndNeverStores()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, 0, "a"));
		env.ctl->onAction(pid, kAllow);
		const PromptView v = env.prompter.asks.value(pid).first;
		QVERIFY(!v.canRemember);
		QCOMPARE(v.identity, QStringLiteral("root"));
		env.prompter.answer(pid, QStringLiteral("pw"), true);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QCOMPARE(env.secrets.data, (QMap<QString, QString>{{"hx", "pw"}}));
	}

	void otherIdentityAlwaysNotSilentWithoutPassword()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, 0, "a"));
		env.ctl->onAction(pid, kAlways);
		env.prompter.answer(pid, QStringLiteral("pw"));
		env.begin(makeReq(kWifi, {}, {}, 0, "b"));
		QVERIFY(!env.results.contains("b"));
	}

	void denyAndCardCancel()
	{
		Env env(dir());
		QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kDeny);
		QCOMPARE(env.results.value("a"), kDenied);
		QVERIFY(env.cards.shown.isEmpty());
		pid = env.begin(makeReq(kWifi, {}, {}, kUid, "b"));
		env.ctl->onAction(pid, kAllow);
		env.prompter.answer(pid, std::nullopt);
		QCOMPARE(env.results.value("b"), kDenied);
	}

	void timeoutAfterFiveMinutes()
	{
		Env env(dir());
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.sched.advance(299 * 1000);
		QVERIFY(!env.results.contains("a"));
		env.sched.advance(2000);
		QCOMPARE(env.results.value("a"), kTimeout);
		QVERIFY(env.cards.shown.isEmpty());
		QVERIFY(!env.cards.infos.isEmpty());
		QVERIFY(env.pending.items.isEmpty());
	}

	void timerCancelledOnFinish()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		env.sched.advance(400 * 1000);
		QCOMPARE(env.results.value("a"), kAuthorized);
	}

	void polkitCancelCancelsSession()
	{
		Env env(dir());
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		env.ctl->cancel(QStringLiteral("a"));
		QCOMPARE(env.results.value("a"), kCancelled);
		QVERIFY(!env.prompter.asks.contains(pid));
	}

	void cancelUnknownPicksDeadOrOnly()
	{
		Env env(dir());
		env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->cancelUnknown([](const AuthRequest &) { return true; });
		QCOMPARE(env.results.value("a"), kCancelled); // the only one
		env.begin(makeReq(kWifi, {}, {}, kUid, "b"));
		env.begin(makeReq(kWifi, {}, {}, kUid, "c"));
		env.ctl->cancelUnknown([](const AuthRequest &) { return true; });
		QVERIFY(!env.results.contains("b") && !env.results.contains("c")); // ambiguous: left to the timeout
		env.ctl->cancelUnknown([](const AuthRequest &r) { return r.cookie != QLatin1String("c"); });
		QCOMPARE(env.results.value("c"), kCancelled);
		QVERIFY(!env.results.contains("b"));
	}

	void closedCardKeepsRequestPending()
	{
		Env env(dir(), QStringLiteral("pw"));
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		const int card = env.onlyCard();
		env.cards.shown.remove(card);
		env.ctl->onCardClosed(card);
		QCOMPARE(env.pending.items.size(), 1);
		QCOMPARE(env.pending.items.first().id, pid);
		env.ctl->onCardAction(card, kAllow); // the old handle is gone
		QVERIFY(!env.results.contains("a"));
		env.ctl->onAction(pid, kRenotify);
		QCOMPARE(env.cards.shown.size(), 1);
		env.ctl->onAction(pid, kAllow);
		QCOMPARE(env.results.value("a"), kAuthorized);
	}

	void unknownCardAndDoubleClickIgnored()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.ctl->onCardAction(999, kAllow);
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		env.ctl->onAction(pid, kAllow);
		QCOMPARE(env.sessions.created.size(), size_t(1));
	}

	void logsNeverContainPasswordOrCmdline()
	{
		static QStringList captured;
		captured.clear();
		auto prev = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &m) {
			captured << m;
		});
		QLoggingCategory::setFilterRules(QStringLiteral("hx.archguard.*=true"));
		{
			Env env(dir(), QStringLiteral("S3cr3t-pw"));
			QString pid = env.begin(
				makeReq(kPk, "/usr/bin/tool", "/usr/bin/tool --api-key TOPSECRET", kUid, "a"));
			env.ctl->onAction(pid, kAllow);
			pid = env.begin(makeReq(kWifi, {}, {}, kUid, "b"));
			env.secrets.clear("hx");
			env.ctl->onAction(pid, kAllow);
			env.prompter.answer(pid, QStringLiteral("Typed-pw-9"));
		}
		qInstallMessageHandler(prev);
		const QString text = captured.join(u'\n');
		QVERIFY(text.contains(QStringLiteral("request")));
		for (const char *secret : {"S3cr3t-pw", "TOPSECRET", "Typed-pw-9"})
			QVERIFY2(!text.contains(QLatin1String(secret)), secret);
	}

	void otpPromptGoesToCard()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.sessions.prompts = 2;
		const QString pid = env.begin(makeReq(kWifi, {}, {}, kUid, "a"));
		env.ctl->onAction(pid, kAllow);
		QVERIFY(env.prompter.asks.contains(pid));
		QVERIFY(!env.prompter.asks.value(pid).first.canRemember);
		env.prompter.answer(pid, QStringLiteral("pw"));
		QCOMPARE(env.results.value("a"), kAuthorized);
	}

	void noUserIdentityFails()
	{
		Env env(dir());
		AuthRequest r = makeReq(kWifi, {}, {}, kUid, "a");
		r.identities.clear();
		env.begin(r);
		QCOMPARE(env.results.value("a"), kFailed);
	}
};

QTEST_GUILESS_MAIN(TestController)
#include "test_controller.moc"
