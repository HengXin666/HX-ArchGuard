#include "core/polkit_cards.h"

#include <QTimer>

namespace ag {

QVariantMap requestInfo(const RequestView &v)
{
	return {{QStringLiteral("pid"), v.id},
			{QStringLiteral("title"), v.title},
			{QStringLiteral("message"), v.message},
			{QStringLiteral("command"), v.command},
			{QStringLiteral("action"), v.action},
			{QStringLiteral("requester"), v.requester},
			{QStringLiteral("who"), v.who},
			{QStringLiteral("identity"), v.identity},
			{QStringLiteral("riskTitle"), v.riskTitle},
			{QStringLiteral("riskReason"), v.riskReason},
			{QStringLiteral("high"), v.high},
			{QStringLiteral("ownIdentity"), v.ownIdentity},
			{QStringLiteral("canAlways"), v.actions.contains(kAlways)}};
}

QVariantMap promptInfo(const PromptView &v)
{
	return {{QStringLiteral("title"), v.title},
			{QStringLiteral("message"), v.message},
			{QStringLiteral("identity"), v.identity},
			{QStringLiteral("prompt"), v.prompt},
			{QStringLiteral("error"), v.error},
			{QStringLiteral("echo"), v.echo},
			{QStringLiteral("canRemember"), v.canRemember},
			{QStringLiteral("high"), v.high}};
}

PolkitCards::PolkitCards(CardModel *model, QObject *parent) : QObject(parent), m_model(model)
{
}

QString PolkitCards::pidOf(int cid) const
{
	for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
		if (it->cid == cid)
			return it.key();
	return {};
}

int PolkitCards::cardOf(const QString &pid) const
{
	return m_entries.value(pid).cid;
}

void PolkitCards::refresh(const QString &pid)
{
	auto it = m_entries.find(pid);
	if (it == m_entries.end())
		return;
	QVariantMap info = it->hasRequest ? requestInfo(it->req) : QVariantMap{{QStringLiteral("pid"), pid}};
	QString kind = QStringLiteral("polkit");
	if (it->prompt) {
		kind = QStringLiteral("password");
		info.insert(QStringLiteral("prompt"), promptInfo(*it->prompt));
		info.insert(QStringLiteral("busy"), it->busy);
		if (!it->hasRequest)
			info.insert(promptInfo(*it->prompt));
	}
	if (it->cid == 0)
		it->cid = m_model->add(kind, info,
							   [this](int cid, const QString &a, const QVariant &arg) { onCard(cid, a, arg); });
	else
		m_model->update(it->cid, kind, info);
}

int PolkitCards::show(const RequestView &view)
{
	Entry &e = m_entries[view.id];
	e.hasRequest = true;
	e.req = view;
	refresh(view.id);
	m_model->setHidden(e.cid, false);
	return e.cid;
}

void PolkitCards::close(int handle)
{
	const QString pid = pidOf(handle);
	if (pid.isEmpty())
		return;
	Entry &e = m_entries[pid];
	if (e.prompt) {
		e.hasRequest = false; // the prompt keeps the card
		refresh(pid);
		return;
	}
	m_model->remove(e.cid);
	m_entries.remove(pid);
}

void PolkitCards::info(const QString &title, const QString &body)
{
	const int cid = m_model->add(QStringLiteral("info"),
								 {{QStringLiteral("title"), title}, {QStringLiteral("message"), body}},
								 [this](int cid, const QString &a, const QVariant &) {
									 if (a == QLatin1String("dismiss"))
										 m_model->remove(cid);
								 });
	QTimer::singleShot(8000, this, [this, cid] { m_model->remove(cid); });
}

void PolkitCards::ask(const QString &pid, const PromptView &view, PromptCallback cb)
{
	Entry &e = m_entries[pid];
	e.prompt = view;
	e.cb = std::move(cb);
	e.busy = false;
	refresh(pid);
	m_model->setHidden(e.cid, false);
}

void PolkitCards::close(const QString &pid)
{
	auto it = m_entries.find(pid);
	if (it == m_entries.end())
		return;
	it->prompt.reset();
	it->cb = nullptr;
	it->busy = false;
	if (it->hasRequest) {
		refresh(pid);
		return;
	}
	m_model->remove(it->cid);
	m_entries.erase(it);
}

void PolkitCards::update(const QList<PendingView> &items)
{
	QVariantList out;
	for (const PendingView &p : items)
		out << QVariantMap{{QStringLiteral("id"), p.id},
						   {QStringLiteral("source"), QStringLiteral("polkit")},
						   {QStringLiteral("title"), p.title},
						   {QStringLiteral("high"), p.high},
						   {QStringLiteral("canAlways"), p.canAlways},
						   {QStringLiteral("hidden"), m_model->isHidden(cardOf(p.id))}};
	m_pending = out;
	emit pendingChanged();
}

void PolkitCards::reshow(const QString &pid)
{
	const int cid = cardOf(pid);
	if (cid && m_model->contains(cid))
		m_model->reshow(cid);
	else if (m_ctl)
		m_ctl->onAction(pid, kRenotify);
}

void PolkitCards::act(const QString &pid, const QString &key)
{
	auto it = m_entries.find(pid);
	if (it != m_entries.end() && it->prompt && key != kDeny) {
		reshow(pid); // a password is needed: bring its card up
		return;
	}
	if (m_ctl)
		m_ctl->onAction(pid, key);
}

void PolkitCards::onCard(int cid, const QString &action, const QVariant &arg)
{
	const QString pid = pidOf(cid);
	if (pid.isEmpty() || action == QLatin1String("dismiss"))
		return; // closed, not denied: the request stays in the tray and the window
	auto it = m_entries.find(pid);
	if (action == QLatin1String("submit") && it->prompt && it->cb) {
		const QVariantMap m = arg.toMap();
		PromptCallback cb = std::move(it->cb);
		it->cb = nullptr;
		it->busy = true;
		refresh(pid);
		cb(m.value(QStringLiteral("password")).toString(), m.value(QStringLiteral("remember")).toBool());
		return;
	}
	if (action == QLatin1String("cancel") && it->prompt && it->cb) {
		PromptCallback cb = std::move(it->cb);
		it->cb = nullptr;
		cb(std::nullopt, false);
		return;
	}
	if (m_ctl && (action == kAllow || action == kDeny || action == kAlways))
		m_ctl->onAction(pid, action);
}

} // namespace ag
