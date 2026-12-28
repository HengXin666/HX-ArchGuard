#include "app/agent_app.h"

#include "app/mock_feed.h"
#include "app/screenshot.h"
#include "core/fakes.h"
#include "core/island_feed.h"
#include "core/log.h"
#include "core/mock_guard.h"
#include "core/secret_store.h"
#include "sys/dbus_guard.h"
#include "sys/island_provider.h"
#include "sys/notice.h"
#include "sys/polkit_listener.h"
#include "sys/session_lookup.h"
#include "ui/app_state.h"
#include "sys/island_handoff.h"
#include "ui/card_notices.h"
#include "ui/tray.h"

#include <notice/notice_host.h>

#include <QDir>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>
#include <unistd.h>

namespace ag {

AgentApp::AgentApp(AgentOptions o, QObject *parent) : QObject(parent), m_opt(std::move(o))
{
}

AgentApp::~AgentApp()
{
	shutdown();
}

void AgentApp::shutdown()
{
	if (m_ctl) {
		for (const QString &pid : m_ctl->pendingIds())
			m_ctl->onAction(pid, kDeny);
	}
}

int AgentApp::start()
{
	const LoadedRules rules = loadRules(userRulesPath());
	if (!rules.ok) {
		qCCritical(lcAgent).noquote() << "built-in risk rules are broken:" << rules.error;
		return 2;
	}
	if (!rules.userError.isEmpty())
		qCWarning(lcAgent).noquote() << "user rules file ignored:" << rules.userError;
	m_classifier = std::make_unique<RiskClassifier>(rules.rules);
	const LoadedTrust trust = loadTrust(userTrustPath());
	if (!trust.error.isEmpty())
		qCCritical(lcAgent).noquote()
			<< "built-in trust entries are broken, nothing is trusted:" << trust.error;
	if (!trust.userError.isEmpty())
		qCWarning(lcAgent).noquote() << "user trust file ignored:" << trust.userError;
	m_trust = std::make_unique<TrustPolicy>(trust.entries);
	qCInfo(lcAgent).noquote() << "trusting" << trust.entries.size() << "entries of trust.toml";
	const QString cfg = defaultConfigDir();
	m_approvals = std::make_unique<ApprovalStore>(
		cfg + (m_opt.mock ? QStringLiteral("/approvals.mock.json") : QStringLiteral("/approvals.json")));
	m_scheduler = std::make_unique<QtScheduler>();
	m_polkit = new PolkitCards(&m_cards, this);

	SessionFactory factory;
	if (m_opt.mock) {
		m_secrets = std::make_unique<MemorySecretStore>();
		m_fakeSessions = std::make_unique<FakeSessions>();
		m_fakeSessions->correct = kMockPassword;
		factory = m_fakeSessions->factory();
		auto *mock = new MockGuardBackend(this);
		seedMockGuard(*mock);
		m_backend = mock;
		seedMockApprovals(*m_approvals);
	} else {
		m_secrets = std::make_unique<SecretToolStore>();
		factory = polkitSessionFactory();
		m_backend = new DBusGuardBackend(this);
	}
	m_guard = new HomeGuard(m_backend, &m_cards, this);
	if (m_opt.mock)
		m_guard->setDescribe(mockWriter); // the mock pids are not real processes

	ControllerDeps d;
	d.classifier = m_classifier.get();
	d.approvals = m_approvals.get();
	d.secrets = m_secrets.get();
	d.cards = m_polkit;
	d.prompter = m_polkit;
	d.pending = m_polkit;
	d.scheduler = m_scheduler.get();
	d.sessionFactory = std::move(factory);
	d.myUid = qint64(::getuid());
	if (!m_opt.mock) {
		d.trust = m_trust.get();
		d.sessionActive = [this] { return sessionIsActiveLocal(m_session); };
		d.trustedNotice = [](const QString &title, const QString &what) {
			pushIslandNotice(QStringLiteral("已自动允许"), title, what);
		};
	}
	m_ctl = std::make_unique<Controller>(std::move(d));
	m_polkit->setController(m_ctl.get());

	AppState::Options so;
	so.screenshot = !m_opt.screenshotDir.isEmpty();
	so.mock = m_opt.mock;
	so.reducedMotion = so.screenshot;
	so.theme = m_opt.theme;
	m_state = new AppState(so, m_approvals.get(), m_polkit, m_guard, this);
	connect(m_polkit, &PolkitCards::pendingChanged, m_state, &AppState::reloadApprovals);

	if (!loadQml())
		return 4;

	if (!so.screenshot)
		startIsland();
	if (!so.screenshot && QSystemTrayIcon::isSystemTrayAvailable())
		m_tray = std::make_unique<Tray>(m_state, m_polkit, m_guard, &m_cards);

	if (m_opt.mock) {
		m_state->setPolkitStatus(QStringLiteral("演示模式: 不连接 polkit, 假密码 %1").arg(kMockPassword));
		feedMock(*m_ctl, *m_polkit, *static_cast<MockGuardBackend *>(m_backend), !so.screenshot);
		if (so.screenshot) {
			auto *runner = new ScreenshotRunner(window("cardWindow"), window("manageWindow"),
												engine().rootObjects().value(0), m_opt.screenshotDir, this);
			QTimer::singleShot(0, runner, &ScreenshotRunner::start);
		}
		return 0;
	}
	const int rc = startPolkit();
	if (rc == 0 && m_opt.notice) {
		const QString mode = m_guard->available() ? m_guard->mode() : QStringLiteral("未运行");
		dailyStartNotice(QStringLiteral("HX ArchGuard 已在运行"),
						 QStringLiteral("系统授权改为侧边卡片审批; 主目录守卫: %1").arg(mode));
	}
	return rc;
}

// HX-Island cards for the pending side cards; [island] enabled=false in hx-archguard-agent.conf turns it off
void AgentApp::startIsland()
{
	if (!QSettings().value(QStringLiteral("island/enabled"), true).toBool())
		return;
	m_islandFeed = new IslandFeed(&m_cards, this);
	m_island = new IslandProvider(m_islandFeed, qint64(::getuid()), this);
	if (!m_island->start())
		return;
	// cards go to the island first while it runs (docs/island.md, 交接); [island] handoff=false keeps them floating
	if (!m_notices || !QSettings().value(QStringLiteral("island/handoff"), true).toBool())
		return;
	m_handoff = new IslandHandoff(this);
	connect(m_handoff, &IslandHandoff::islandInputChanged, m_islandFeed,
			&IslandFeed::setIslandInput);
	connect(m_handoff, &IslandHandoff::islandInputChanged, m_cardNotices,
			&CardNotices::setIslandInput);
	m_handoff->start(m_island);
	m_notices->setHandoff(m_handoff);
}

QQmlApplicationEngine &AgentApp::engine()
{
	return m_engine;
}

bool AgentApp::loadQml()
{
	// placement, stacking and the island handoff of the card window come from HX-UI-Qt's NoticeHost; [cards] corner
	// = top-right (default) | top-left | bottom-right | bottom-left
	m_notices = new hxui::NoticeHost(this);
	m_notices->setCorner(QSettings().value(QStringLiteral("cards/corner"), QStringLiteral("top-right")).toString());
	m_notices->setProperty("layerScope", QStringLiteral("hx-archguard-cards"));
	m_cardNotices = new CardNotices(&m_cards, m_notices, this);
	QQmlContext *ctx = m_engine.rootContext();
	ctx->setContextProperty(QStringLiteral("notices"), m_notices);
	ctx->setContextProperty(QStringLiteral("cards"), &m_cards);
	ctx->setContextProperty(QStringLiteral("guard"), m_guard);
	ctx->setContextProperty(QStringLiteral("polkit"), m_polkit);
	ctx->setContextProperty(QStringLiteral("app"), m_state);
	m_engine.loadFromModule("ArchGuard", "Main");
	if (m_engine.rootObjects().isEmpty()) {
		qCCritical(lcAgent) << "the QML interface failed to load";
		return false;
	}
	QQuickWindow *cardsWin = window("cardWindow");
	QQuickWindow *manage = window("manageWindow");
	if (!cardsWin || !manage) {
		qCCritical(lcAgent) << "Main.qml has no cardWindow / manageWindow";
		return false;
	}
	if (m_opt.screenshotDir.isEmpty())
		m_notices->setWindow(cardsWin);
	return true;
}

QQuickWindow *AgentApp::window(const char *property) const
{
	if (m_engine.rootObjects().isEmpty())
		return nullptr;
	return qobject_cast<QQuickWindow *>(m_engine.rootObjects().first()->property(property).value<QObject *>());
}

int AgentApp::startPolkit()
{
	QString error;
	const QString sid = findGraphicalSession(::getuid(), &error);
	if (sid.isEmpty()) {
		qCCritical(lcAgent).noquote() << "cannot find the graphical session:" << error;
		return 3;
	}
	m_session = sid;
	m_listener = std::make_unique<PolkitListener>();
	m_listener->setController(m_ctl.get());
	if (!m_listener->registerForSession(sid, &error)) {
		qCCritical(lcAgent).noquote() << "registering the polkit agent failed:" << error;
		return 3;
	}
	qCInfo(lcAgent).noquote() << kReadyLine << sid;
	m_state->setPolkitStatus(QStringLiteral("已注册到会话 %1").arg(sid));
	sdNotify(QStringLiteral("READY=1\nSTATUS=registered for session %1").arg(sid));
	return 0;
}

} // namespace ag
