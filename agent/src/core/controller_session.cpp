#include "core/controller.h"

#include "core/controller_p.h"
#include "core/log.h"

namespace ag {

void Controller::startSession(Pending &p, const QString &password, const QString &source)
{
	p.source = source;
	p.password = password;
	p.answered = false;
	retireSession(p);
	const QString pid = p.id();
	SessionHandlers h;
	h.request = [this, pid](const QString &prompt, bool echo) { onSessionRequest(pid, prompt, echo); };
	h.showError = [pid](const QString &) {
		qCInfo(lcAgent).noquote() << "request" << pid << ": authentication error message (hidden)";
	};
	h.showInfo = [pid](const QString &) {
		qCInfo(lcAgent).noquote() << "request" << pid << ": PAM info message (hidden)";
	};
	h.completed = [this, pid](bool gained) { onSessionCompleted(pid, gained); };
	p.session = d.sessionFactory(*p.ident, p.req.cookie, std::move(h));
	p.session->initiate();
}

void Controller::onSessionRequest(const QString &pid, const QString &prompt, bool echo)
{
	Pending *p = find(pid);
	if (!p || !p->session)
		return;
	if (!p->answered && !echo && p->password) {
		p->answered = true;
		p->session->response(*p->password);
		return;
	}
	// a second question (OTP) or an echoed one goes to the card
	PromptView v;
	v.title = cardTitle(p->risk.high);
	v.message = p->req.message;
	v.identity = p->ident->label();
	v.prompt = prompt;
	v.echo = echo;
	v.canRemember = false;
	v.high = p->risk.high;
	AuthSession *session = p->session.get();
	d.prompter->ask(pid, v, [this, pid, session](std::optional<QString> pw, bool) {
		collect();
		Pending *q = find(pid);
		if (!q || q->finished || q->session.get() != session)
			return;
		if (!pw)
			finish(*q, kDenied);
		else
			session->response(*pw);
	});
}

void Controller::onSessionCompleted(const QString &pid, bool gained)
{
	Pending *p = find(pid);
	if (!p || p->finished)
		return;
	retireSession(*p); // ended; nothing to cancel
	if (gained) {
		if (p->remember && !p->risk.high) {
			d.approvals->reload();
			const Approval a = d.approvals->add(p->req);
			qCInfo(lcAgent).noquote() << "remembered approval" << a.id << "(" << p->req.actionId << ")";
		}
		const QString title = p->trustedTitle, what = p->trustedWhat;
		finish(*p, kAuthorized);
		if (!title.isEmpty() && d.trustedNotice)
			d.trustedNotice(title, what);
		return;
	}
	if (p->source == QLatin1String("stored")) {
		qCWarning(lcAgent).noquote() << "saved password rejected, deleting it and asking (request" << pid
									 << ")";
		d.secrets->clear(p->ident->name);
		p->trustedTitle.clear();
		if (p->card) {
			d.cards->close(p->card);
			p->card = 0;
		}
		askPassword(*p, QStringLiteral("已保存的密码无效 (可能已修改), 请重新输入"));
		return;
	}
	if (++p->attempts >= kMaxCardAttempts) {
		qCWarning(lcAgent).noquote() << "request" << pid << ":" << p->attempts
									 << "wrong passwords, giving up";
		finish(*p, kFailed);
		return;
	}
	askPassword(*p, QStringLiteral("密码错误, 请重试"));
}

} // namespace ag
