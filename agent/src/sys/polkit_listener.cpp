#include "sys/polkit_listener.h"

#include "core/log.h"
#include "core/procinfo.h"
#include "core/requester.h"

#include <QPointer>
#include <grp.h>
#include <polkitqt1-agent-session.h>
#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>
#include <polkitqt1-subject.h>
#include <pwd.h>

namespace ag {
namespace {

QString userName(uid_t uid)
{
	if (const passwd *pw = ::getpwuid(uid))
		return QString::fromLocal8Bit(pw->pw_name);
	return QString::number(uid);
}

QList<Identity> toIdentities(const PolkitQt1::Identity::List &ids)
{
	QList<Identity> out;
	for (PolkitQt1::Identity id : ids) { // the conversions are not const
		const QString s = id.toString();
		if (s.startsWith(QStringLiteral("unix-user:"))) {
			const uid_t uid = id.toUnixUserIdentity().uid();
			out << Identity{QStringLiteral("user"), qint64(uid), userName(uid)};
		} else if (s.startsWith(QStringLiteral("unix-group:"))) {
			out << Identity{QStringLiteral("group"), -1, s.section(u':', 1)};
		} else if (s.startsWith(QStringLiteral("unix-netgroup:"))) {
			out << Identity{QStringLiteral("netgroup"), -1, s.section(u':', 1)};
		}
	}
	return out;
}

class QtAuthSession : public AuthSession {
public:
	QtAuthSession(const Identity &ident, const QString &cookie, SessionHandlers h) : m_h(std::move(h))
	{
		using S = PolkitQt1::Agent::Session;
		S *s = new S(PolkitQt1::UnixUserIdentity(uid_t(ident.uid)), cookie);
		m_s = s;
		QObject::connect(s, &S::request, s,
						 [this](const QString &prompt, bool echo) { m_h.request(prompt, echo); });
		QObject::connect(s, &S::showError, s, [this](const QString &t) { m_h.showError(t); });
		QObject::connect(s, &S::showInfo, s, [this](const QString &t) { m_h.showInfo(t); });
		QObject::connect(s, &S::completed, s, [this, s](bool gained) {
			s->disconnect();
			m_h.completed(gained);
		});
	}
	~QtAuthSession() override
	{
		if (m_s) {
			m_s->disconnect();
			m_s->deleteLater(); // may be inside one of its signals
		}
	}
	void initiate() override
	{
		m_s->initiate();
	}
	void response(const QString &text) override
	{
		m_s->setResponse(text);
	}
	void cancel() override
	{
		if (m_s) {
			m_s->disconnect();
			m_s->cancel();
		}
	}

private:
	SessionHandlers m_h;
	QPointer<PolkitQt1::Agent::Session> m_s;
};

} // namespace

PolkitListener::PolkitListener(QObject *parent) : PolkitQt1::Agent::Listener(parent)
{
}

bool PolkitListener::registerForSession(const QString &sessionId, QString *error)
{
	QString tapError;
	if (!m_cancelTap.install(kAgentObjectPath, &tapError))
		qCWarning(lcAgent).noquote() << "cannot watch polkit cancellations:" << tapError;
	PolkitQt1::UnixSessionSubject subject(sessionId);
	if (registerListener(subject, kAgentObjectPath))
		return true;
	if (error)
		*error = QStringLiteral("polkit refused the registration (another agent for this session?)");
	return false;
}

void PolkitListener::initiateAuthentication(const QString &actionId, const QString &message,
											const QString &iconName, const PolkitQt1::Details &details,
											const QString &cookie, const PolkitQt1::Identity::List &identities,
											PolkitQt1::Agent::AsyncResult *result)
{
	AuthRequest req;
	req.actionId = actionId;
	req.message = message;
	req.iconName = iconName;
	req.cookie = cookie;
	Details raw;
	for (const QString &k : details.keys())
		raw.insert(k, details.lookup(k));
	req.details = enrichDetails(raw);
	req.who = describeRequester(req.details.value(QStringLiteral("polkit.subject-pid")).toLongLong(),
								req.program(), req.commandLine());
	req.identities = toIdentities(identities);
	if (!m_ctl) {
		result->setError(QStringLiteral("agent not ready"));
		result->setCompleted();
		return;
	}
	m_ctl->begin(req, [result](const QString &r) {
		// authorized / failed end normally; polkit reads the helper's verdict itself
		if (r != kAuthorized && r != kFailed)
			result->setError(QStringLiteral("Authentication ") + r);
		result->setCompleted();
	});
}

bool PolkitListener::initiateAuthenticationFinish()
{
	return true;
}

void PolkitListener::cancelAuthentication()
{
	// runs inside polkitd's CancelAuthentication(cookie) call, which the tap has already seen
	if (!m_ctl)
		return;
	const QStringList cookies = m_cancelTap.take();
	for (const QString &cookie : cookies)
		m_ctl->cancel(cookie);
	if (cookies.isEmpty()) // no tap: end the requests whose processes are gone, or the only one
		m_ctl->cancelUnknown([](const AuthRequest &r) { return requestProcessesAlive(r.details); });
}

SessionFactory polkitSessionFactory()
{
	return [](const Identity &ident, const QString &cookie, SessionHandlers h) -> std::unique_ptr<AuthSession> {
		return std::make_unique<QtAuthSession>(ident, cookie, std::move(h));
	};
}

} // namespace ag
