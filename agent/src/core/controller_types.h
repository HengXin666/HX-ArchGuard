// What the polkit controller talks to; each piece has a fake in core/fakes.h
#pragma once

#include "core/request.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>

namespace ag {

inline const QString kAllow = QStringLiteral("allow");
inline const QString kDeny = QStringLiteral("deny");
inline const QString kAlways = QStringLiteral("always");
inline const QString kRenotify = QStringLiteral("renotify");

inline const QString kAuthorized = QStringLiteral("authorized");
inline const QString kFailed = QStringLiteral("failed");
inline const QString kDenied = QStringLiteral("denied");
inline const QString kTimeout = QStringLiteral("timeout");
inline const QString kCancelled = QStringLiteral("cancelled");

// a request card: plain fields, the UI escapes nothing
struct RequestView {
	QString id, title, message, command, action, identity, icon, riskTitle, riskReason;
	QString requester; // the asking process's executable, for the island card
	QVariantMap who;   // core/requester: the app / agent / terminal behind the request, display only
	bool high = false;
	bool ownIdentity = false; // the user's own password authenticates it (a saved one may be used)
	QStringList actions; // allow, deny[, always]
};

struct PromptView {
	QString title, message, identity;
	QString prompt = QStringLiteral("密码:");
	QString error;
	bool echo = false;
	bool canRemember = true;
	bool high = false;
};

struct PendingView {
	QString id, title;
	bool high = false;
	bool canAlways = false;
};

// Shows request cards. Handles are > 0.
class RequestSink {
public:
	virtual ~RequestSink() = default;
	virtual int show(const RequestView &view) = 0;
	virtual void close(int handle) = 0;
	virtual void info(const QString &title, const QString &body) = 0;
};

// password: nullopt = the user cancelled
using PromptCallback = std::function<void(std::optional<QString> password, bool remember)>;

class Prompter {
public:
	virtual ~Prompter() = default;
	virtual void ask(const QString &pid, const PromptView &view, PromptCallback cb) = 0;
	virtual void close(const QString &pid) = 0;
};

class PendingSink {
public:
	virtual ~PendingSink() = default;
	virtual void update(const QList<PendingView> &items) = 0;
};

class Scheduler {
public:
	virtual ~Scheduler() = default;
	virtual int callLater(int ms, std::function<void()> fn) = 0;
	virtual void cancel(int id) = 0;
};

struct SessionHandlers {
	std::function<void(const QString &prompt, bool echo)> request;
	std::function<void(const QString &text)> showError;
	std::function<void(const QString &text)> showInfo;
	std::function<void(bool gained)> completed;
};

// One PAM conversation through polkit-agent-helper-1
class AuthSession {
public:
	virtual ~AuthSession() = default;
	virtual void initiate() = 0;
	virtual void response(const QString &text) = 0;
	virtual void cancel() = 0;
};

using SessionFactory = std::function<std::unique_ptr<AuthSession>(
	const Identity &identity, const QString &cookie, SessionHandlers handlers)>;

class SecretStore {
public:
	virtual ~SecretStore() = default;
	virtual std::optional<QString> get(const QString &user) = 0;
	virtual bool store(const QString &user, const QString &password) = 0;
	virtual void clear(const QString &user) = 0;
};

} // namespace ag
