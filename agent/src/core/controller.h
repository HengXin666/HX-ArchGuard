// Polkit decision logic: risk, remembered approvals, saved password, cards, timeouts. No GUI, no polkit-qt.
#pragma once

#include "core/approvals.h"
#include "core/controller_types.h"
#include "core/risk.h"
#include "core/trust.h"

#include <map>
#include <vector>

namespace ag {

constexpr int kTimeoutMs = 300 * 1000;
constexpr int kMaxCardAttempts = 3;

using DoneCallback = std::function<void(const QString &result)>;

struct ControllerDeps {
	const RiskClassifier *classifier = nullptr;
	ApprovalStore *approvals = nullptr;
	SecretStore *secrets = nullptr;
	RequestSink *cards = nullptr;
	Prompter *prompter = nullptr;
	PendingSink *pending = nullptr;
	Scheduler *scheduler = nullptr;
	SessionFactory sessionFactory;
	qint64 myUid = -1;
	int timeoutMs = kTimeoutMs;
	// the owner's own tools (trust.toml); null trusts nothing
	const TrustPolicy *trust = nullptr;
	// whether the agent's session is the active local one, asked only when an entry could match
	std::function<bool()> sessionActive;
	// a trusted request was approved without a card: title (the entry's), body (program basename)
	std::function<void(const QString &title, const QString &body)> trustedNotice;
};

class Controller {
public:
	explicit Controller(ControllerDeps deps);
	~Controller();

	// from polkit
	void begin(const AuthRequest &req, DoneCallback done);
	void cancel(const QString &cookie);
	// polkit-qt's cancel names no cookie: cancel the requests whose processes are gone, or the only one
	void cancelUnknown(const std::function<bool(const AuthRequest &)> &alive);

	// from the user
	void onAction(const QString &pid, const QString &key);
	void onCardAction(int handle, const QString &key);
	void onCardClosed(int handle);

	QStringList pendingIds() const;
	bool isPending(const QString &pid) const;

private:
	struct Pending;
	Pending *find(const QString &pid) const;
	bool isSelf(const std::optional<Identity> &ident) const;
	bool approveTrusted(Pending &p);
	void proceed(Pending &p);
	void askPassword(Pending &p, const QString &error, const QString &prompt = QStringLiteral("密码:"),
					 bool echo = false);
	void onCard(const QString &pid, std::optional<QString> password, bool remember);
	void startSession(Pending &p, const QString &password, const QString &source);
	void onSessionRequest(const QString &pid, const QString &prompt, bool echo);
	void onSessionCompleted(const QString &pid, bool gained);
	void showCard(Pending &p);
	void onTimeout(const QString &pid);
	void finish(Pending &p, const QString &result);
	void updatePending();
	void retireSession(Pending &p);
	void collect();

	ControllerDeps d;
	std::map<QString, std::unique_ptr<Pending>> m_pending;
	// finished requests and sessions die on the next entry, never inside their own callbacks
	std::vector<std::unique_ptr<Pending>> m_retiredPending;
	std::vector<std::unique_ptr<AuthSession>> m_retiredSessions;
};

} // namespace ag
