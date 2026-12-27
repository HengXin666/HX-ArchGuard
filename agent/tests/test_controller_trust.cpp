// The controller with trust.toml: the owner's own tools approved without a card, and when that does
// not apply
#include "core/controller.h"
#include "core/fakes.h"
#include "core/secret_store.h"
#include "helpers.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace ag;

namespace
{

const QString kDns = QStringLiteral("org.freedesktop.resolve1.set-dns-servers");
const QString kMihomo = QStringLiteral("/home/hx/.local/share/hx-pxy-client/bin/mihomo");

struct Env {
	explicit Env(const QString &dir, std::optional<QString> stored = std::nullopt)
		: classifier(loadRules().rules, kHome), approvals(dir + QStringLiteral("/approvals.json"))
	{
		if (stored)
			secrets.data.insert(QStringLiteral("hx"), *stored);
		trust =
			TrustPolicy({TrustEntry{"hx-pxy-dns", "Mihomo 设置 DNS", {kDns}, {kMihomo}, {}, {}}});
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
		d.trust = &trust;
		d.sessionActive = [this] { return active; };
		d.trustedNotice = [this](const QString &t, const QString &w) { notices << t + u'|' + w; };
		ctl = std::make_unique<Controller>(std::move(d));
	}
	QString begin(const AuthRequest &req)
	{
		ctl->begin(req, [this, c = req.cookie](const QString &r) { results.insert(c, r); });
		return req.shortId();
	}

	RiskClassifier classifier;
	ApprovalStore approvals;
	MemorySecretStore secrets;
	RecordingCards cards;
	ScriptedPrompter prompter;
	RecordingPending pending;
	ManualScheduler sched;
	FakeSessions sessions;
	TrustPolicy trust;
	bool active = true;
	QStringList notices;
	std::unique_ptr<Controller> ctl;
	QMap<QString, QString> results;
};

AuthRequest fromMihomo(const QString &cookie, qint64 requesterUid = kUid)
{
	AuthRequest r = makeReq(kDns, {}, {}, kUid, cookie);
	r.details.insert(QStringLiteral("requester"), kMihomo);
	r.details.insert(QStringLiteral("requester-uid"), QString::number(requesterUid));
	return r;
}

} // namespace

class TestControllerTrust : public QObject
{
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
	// a high-risk action (network) from the owner's own tool: no card, the saved password, a
	// notice, a log line
	void trustedRequestIsApprovedWithoutCard()
	{
		Env env(dir(), QStringLiteral("pw"));
		env.begin(fromMihomo("a"));
		QCOMPARE(env.results.value("a"), kAuthorized);
		QVERIFY(env.cards.history.isEmpty());
		QVERIFY(env.prompter.asks.isEmpty());
		QCOMPARE(env.notices, QStringList{"Mihomo 设置 DNS|mihomo"});
		QVERIFY(env.approvals.list().isEmpty()); // trust is not a remembered approval
	}

	void trustedNeedsPasswordSessionAndUid()
	{
		Env env(dir()); // no saved password
		env.begin(fromMihomo("a"));
		QVERIFY(!env.results.contains("a"));
		QCOMPARE(env.cards.shown.size(), 1);

		Env inactive(dir(), QStringLiteral("pw"));
		inactive.active = false;
		inactive.begin(fromMihomo("b"));
		QVERIFY(!inactive.results.contains("b"));
		QCOMPARE(inactive.cards.shown.size(), 1);

		Env other(dir(), QStringLiteral("pw"));
		other.begin(fromMihomo("c", kUid + 1));
		QVERIFY(!other.results.contains("c"));
		QVERIFY(other.notices.isEmpty());
	}

	void trustedWithStalePasswordAsksAndDoesNotAnnounce()
	{
		Env env(dir(), QStringLiteral("old"));
		const QString pid = env.begin(fromMihomo("a"));
		QVERIFY(env.prompter.asks.contains(pid));
		env.prompter.answer(pid, QStringLiteral("pw"), false);
		QCOMPARE(env.results.value("a"), kAuthorized);
		QVERIFY(env.notices.isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestControllerTrust)
#include "test_controller_trust.moc"
