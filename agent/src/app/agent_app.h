// Wires the controller, the guard client, the cards and the QML windows, for the real agent or mock mode
#pragma once

#include "core/approvals.h"
#include "core/card_model.h"
#include "core/controller.h"
#include "core/home_guard.h"
#include "core/polkit_cards.h"
#include "core/risk.h"

#include <QObject>
#include <QQmlApplicationEngine>
#include <memory>

class QQuickWindow;
namespace hxui {
class NoticeHost;
}

namespace ag {

class AppState;
class FakeSessions;
class GuardBackend;
class CardNotices;
class IslandFeed;
class IslandHandoff;
class IslandProvider;
class PolkitListener;
class Tray;

struct AgentOptions {
	bool mock = false;
	QString screenshotDir;
	QString theme;
	bool notice = true;
};

class AgentApp : public QObject {
	Q_OBJECT
public:
	explicit AgentApp(AgentOptions o, QObject *parent = nullptr);
	~AgentApp() override;

	// 0 when running; otherwise the process exit code
	int start();
	void shutdown();

	inline static const QString kReadyLine = QStringLiteral("REGISTERED hx-archguard-agent for session");

private:
	bool loadQml();
	void startIsland();
	int startPolkit();
	QQuickWindow *window(const char *property) const;
	QQmlApplicationEngine &engine();

	AgentOptions m_opt;
	CardModel m_cards;
	std::unique_ptr<RiskClassifier> m_classifier;
	std::unique_ptr<TrustPolicy> m_trust;
	QString m_session;
	std::unique_ptr<ApprovalStore> m_approvals;
	std::unique_ptr<SecretStore> m_secrets;
	std::unique_ptr<Scheduler> m_scheduler;
	std::unique_ptr<FakeSessions> m_fakeSessions;
	PolkitCards *m_polkit = nullptr;
	GuardBackend *m_backend = nullptr;
	HomeGuard *m_guard = nullptr;
	AppState *m_state = nullptr;
	IslandFeed *m_islandFeed = nullptr;
	IslandProvider *m_island = nullptr;
	IslandHandoff *m_handoff = nullptr;
	hxui::NoticeHost *m_notices = nullptr;
	CardNotices *m_cardNotices = nullptr;
	std::unique_ptr<Controller> m_ctl;
	std::unique_ptr<PolkitListener> m_listener;
	std::unique_ptr<Tray> m_tray;
	QQmlApplicationEngine m_engine;
};

} // namespace ag
