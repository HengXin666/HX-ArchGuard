#include "core/controller.h"

#include "core/controller_p.h"
#include "core/log.h"

#include <QFileInfo>

namespace ag {

QString cardTitle(bool high)
{
	return high ? QStringLiteral("高风险操作需要授权") : QStringLiteral("需要授权");
}

QString plain(const QString &text)
{
	return text.simplified();
}

Controller::Controller(ControllerDeps deps) : d(std::move(deps))
{
}

Controller::~Controller()
{
	for (auto &[id, p] : m_pending) {
		if (p->timer)
			d.scheduler->cancel(p->timer);
		if (p->session)
			p->session->cancel();
	}
}

void Controller::collect()
{
	m_retiredPending.clear();
	m_retiredSessions.clear();
}

Controller::Pending *Controller::find(const QString &pid) const
{
	auto it = m_pending.find(pid);
	return it == m_pending.end() ? nullptr : it->second.get();
}

bool Controller::isPending(const QString &pid) const
{
	return find(pid) != nullptr;
}

QStringList Controller::pendingIds() const
{
	QStringList out;
	for (const auto &[id, p] : m_pending)
		out << id;
	return out;
}

bool Controller::isSelf(const std::optional<Identity> &ident) const
{
	return ident && ident->kind == QLatin1String("user") && ident->uid == d.myUid;
}

void Controller::begin(const AuthRequest &req, DoneCallback done)
{
	collect();
	auto owned = std::make_unique<Pending>();
	Pending &p = *owned;
	p.req = req;
	p.risk = d.classifier->classify(req);
	p.ident = pickIdentity(req.identities, d.myUid);
	p.done = std::move(done);
	const QString pid = p.id();
	if (auto old = m_pending.find(pid); old != m_pending.end())
		finish(*old->second, kCancelled); // same cookie twice: polkit gave up on the first
	m_pending[pid] = std::move(owned);
	qCInfo(lcAgent).noquote() << "request" << req.logRepr() << "risk="
							  << (p.risk.ruleId.isEmpty() ? QStringLiteral("normal") : p.risk.ruleId)
							  << "ident=" << (p.ident ? p.ident->label() : QStringLiteral("-"));
	if (!p.ident) {
		qCWarning(lcAgent).noquote() << "request" << pid << "has no unix user identity";
		finish(p, kFailed);
		return;
	}
	p.timer = d.scheduler->callLater(d.timeoutMs, [this, pid] { onTimeout(pid); });

	if (approveTrusted(p))
		return;
	if (!p.risk.high && isSelf(p.ident)) {
		d.approvals->reload();
		if (auto approval = d.approvals->find(req)) {
			if (auto stored = d.secrets->get(p.ident->name)) {
				qCInfo(lcAgent).noquote()
					<< "request" << pid << "matches approval" << approval->id << ", approving silently";
				d.approvals->touch(approval->id);
				p.silent = true;
				startSession(p, *stored, QStringLiteral("stored"));
				return;
			}
		}
	}
	showCard(p);
}

// trust.toml: the owner's own tool, approved with the saved password; with no saved password the
// card shows as usual
bool Controller::approveTrusted(Pending &p)
{
	if (!d.trust || !isSelf(p.ident))
		return false;
	const TrustEntry *e = d.trust->match(trustSubjectOf(p.req, true), d.myUid);
	if (!e)
		return false;
	const QString pid = p.id();
	if (!d.sessionActive || !d.sessionActive()) {
		qCInfo(lcAgent).noquote() << "request" << pid << "matches trust" << e->id
								  << "but the session is not active, card";
		return false;
	}
	auto stored = d.secrets->get(p.ident->name);
	if (!stored) {
		qCInfo(lcAgent).noquote() << "request" << pid << "matches trust" << e->id
								  << "but no password is saved, card";
		return false;
	}
	const QString who = QFileInfo(p.req.details.value(QStringLiteral("requester"))).fileName();
	qCInfo(lcAgent).noquote() << "request" << pid << "trusted by" << e->id << "requester=" << who
							  << "risk="
							  << (p.risk.ruleId.isEmpty() ? QStringLiteral("normal")
														  : p.risk.ruleId)
							  << ", approving silently";
	p.silent = true;
	p.trustedTitle = e->title;
	p.trustedWhat = p.req.program().isEmpty() ? who : QFileInfo(p.req.program()).fileName();
	startSession(p, *stored, QStringLiteral("stored"));
	return true;
}

void Controller::cancel(const QString &cookie)
{
	collect();
	std::vector<Pending *> hit;
	for (auto &[id, p] : m_pending)
		if (p->req.cookie == cookie)
			hit.push_back(p.get());
	for (Pending *p : hit) {
		qCInfo(lcAgent).noquote() << "request" << p->id() << "cancelled by polkit";
		finish(*p, kCancelled);
	}
}

void Controller::cancelUnknown(const std::function<bool(const AuthRequest &)> &alive)
{
	collect();
	std::vector<Pending *> dead;
	for (auto &[id, p] : m_pending)
		if (!alive(p->req))
			dead.push_back(p.get());
	if (dead.empty() && m_pending.size() == 1)
		dead.push_back(m_pending.begin()->second.get());
	if (dead.empty()) {
		qCInfo(lcAgent) << "polkit cancelled a request that cannot be identified; the timeout ends it";
		return;
	}
	for (Pending *p : dead) {
		qCInfo(lcAgent).noquote() << "request" << p->id() << "cancelled by polkit";
		finish(*p, kCancelled);
	}
}

void Controller::onAction(const QString &pid, const QString &key)
{
	collect();
	Pending *p = find(pid);
	if (!p || p->finished)
		return;
	if (key == kDeny) {
		qCInfo(lcAgent).noquote() << "user denied request" << pid;
		finish(*p, kDenied);
	} else if (key == kAllow || key == kAlways) {
		if (p->session)
			return; // authenticating; ignore a second click
		p->remember = key == kAlways && !p->risk.high;
		qCInfo(lcAgent).noquote() << "user" << (p->remember ? "always-allowed" : "allowed") << "request"
								  << pid;
		proceed(*p);
	} else if (key == kRenotify) {
		showCard(*p);
	}
}

void Controller::onCardAction(int handle, const QString &key)
{
	if (handle <= 0)
		return;
	for (auto &[id, p] : m_pending) {
		if (p->card == handle) {
			onAction(id, key);
			return;
		}
	}
}

void Controller::onCardClosed(int handle)
{
	if (handle <= 0)
		return;
	for (auto &[id, p] : m_pending)
		if (p->card == handle)
			p->card = 0; // still listed in the tray and the window
}

void Controller::proceed(Pending &p)
{
	std::optional<QString> stored;
	if (isSelf(p.ident))
		stored = d.secrets->get(p.ident->name);
	if (stored)
		startSession(p, *stored, QStringLiteral("stored"));
	else
		askPassword(p, QString());
}

void Controller::askPassword(Pending &p, const QString &error, const QString &prompt, bool echo)
{
	PromptView v;
	v.title = cardTitle(p.risk.high);
	v.message = p.req.message;
	v.identity = p.ident ? p.ident->label() : QStringLiteral("?");
	v.prompt = prompt;
	v.error = error;
	v.echo = echo;
	v.canRemember = isSelf(p.ident);
	v.high = p.risk.high;
	const QString pid = p.id();
	d.prompter->ask(pid, v, [this, pid](std::optional<QString> pw, bool remember) {
		onCard(pid, std::move(pw), remember);
	});
}

void Controller::onCard(const QString &pid, std::optional<QString> password, bool remember)
{
	collect();
	Pending *p = find(pid);
	if (!p || p->finished)
		return;
	if (!password) {
		qCInfo(lcAgent).noquote() << "user cancelled the password card of request" << pid;
		finish(*p, kDenied);
		return;
	}
	p->storePassword = remember && isSelf(p->ident);
	startSession(*p, *password, QStringLiteral("card"));
}

void Controller::showCard(Pending &p)
{
	if (p.card)
		d.cards->close(p.card);
	RequestView v;
	v.id = p.id();
	v.title = cardTitle(p.risk.high);
	v.message = plain(p.req.message).isEmpty() ? p.req.actionId : plain(p.req.message);
	if (!p.req.program().isEmpty()) {
		QString cmd = plain(p.req.commandLine());
		if (cmd.isEmpty())
			cmd = p.req.program();
		v.command = cmd.size() > 160 ? cmd.left(159) + u'…' : cmd;
	} else if (!p.req.caller().isEmpty()) {
		v.command = p.req.caller();
	}
	v.action = p.req.actionId;
	v.requester = p.req.details.value(QStringLiteral("requester"));
	v.who = p.req.who;
	v.identity = p.ident ? p.ident->label() : QString();
	v.icon = p.req.iconName;
	v.high = p.risk.high;
	v.ownIdentity = isSelf(p.ident);
	v.riskTitle = p.risk.title;
	v.riskReason = p.risk.reasons.value(0);
	v.actions = {kAllow, kDeny};
	if (!p.risk.high)
		v.actions << kAlways;
	p.card = d.cards->show(v);
	updatePending();
}

void Controller::onTimeout(const QString &pid)
{
	collect();
	Pending *p = find(pid);
	if (!p || p->finished)
		return;
	qCInfo(lcAgent).noquote() << "request" << pid << "unanswered for 5 minutes, cancelled";
	p->timer = 0;
	const QString message = plain(p->req.message);
	finish(*p, kTimeout);
	d.cards->info(QStringLiteral("授权请求已超时取消"), message);
}

void Controller::retireSession(Pending &p)
{
	if (p.session)
		m_retiredSessions.push_back(std::move(p.session));
}

void Controller::finish(Pending &p, const QString &result)
{
	if (p.finished)
		return;
	p.finished = true;
	const QString pid = p.id();
	if (p.timer)
		d.scheduler->cancel(p.timer);
	p.timer = 0;
	if (p.session) {
		p.session->cancel();
		retireSession(p);
	}
	if (p.card)
		d.cards->close(p.card);
	p.card = 0;
	d.prompter->close(pid);
	if (result == kAuthorized && p.source == QLatin1String("card") && p.storePassword && p.password)
		d.secrets->store(p.ident->name, *p.password);
	p.password.reset();
	qCInfo(lcAgent).noquote() << "request" << pid << "ended:" << result << (p.silent ? "(silent)" : "");
	DoneCallback done = std::move(p.done);
	if (auto it = m_pending.find(pid); it != m_pending.end() && it->second.get() == &p) {
		m_retiredPending.push_back(std::move(it->second));
		m_pending.erase(it);
	}
	updatePending();
	if (done)
		done(result);
}

void Controller::updatePending()
{
	QList<PendingView> items;
	for (const auto &[id, p] : m_pending) {
		const QString msg = plain(p->req.message);
		items << PendingView{id, msg.isEmpty() ? p->req.actionId : msg, p->risk.high, !p->risk.high};
	}
	d.pending->update(items);
}

} // namespace ag
