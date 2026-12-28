#include "core/home_guard.h"

#include "core/log.h"
#include "core/requester.h"

namespace ag {

QString guardKey(const QString &exe, const QString &name)
{
	return exe + u'\n' + name;
}

HomeGuard::HomeGuard(GuardBackend *backend, CardModel *cards, QObject *parent)
	: QObject(parent), m_backend(backend), m_cards(cards),
	  m_describe([](const HomeEvent &e) { return describeRequester(e.pid, {}, {}, e.exe, e.comm); })
{
	connect(m_backend, &GuardBackend::availableChanged, this, &HomeGuard::onAvailable);
	connect(m_backend, &GuardBackend::event, this, &HomeGuard::handleEvent);
	connect(m_cards, &CardModel::changed, this, &HomeGuard::pendingChanged);
	if (m_backend->available())
		onAvailable(true);
}

QVariantList HomeGuard::rules() const
{
	QVariantList out;
	for (const GuardRule &r : m_rules)
		out << ruleRow(r);
	return out;
}

QVariantList HomeGuard::events() const
{
	QVariantList out;
	for (auto it = m_events.crbegin(); it != m_events.crend(); ++it)
		out << eventRow(*it);
	return out;
}

QVariantList HomeGuard::pending() const
{
	QVariantList out;
	for (auto it = m_open.begin(); it != m_open.end(); ++it)
		out << QVariantMap{{QStringLiteral("id"), QString::number(it.key())},
						   {QStringLiteral("cid"), it.key()},
						   {QStringLiteral("source"), QStringLiteral("home")},
						   {QStringLiteral("title"), cardSentence(it->event)},
						   {QStringLiteral("high"), false},
						   {QStringLiteral("hidden"), m_cards->isHidden(it.key())}};
	return out;
}

void HomeGuard::setError(const QString &e)
{
	if (e.isEmpty())
		return;
	m_error = e;
	qCWarning(lcGuard).noquote() << "home guard:" << e;
	emit errorChanged();
}

void HomeGuard::onAvailable(bool up)
{
	if (up) {
		m_backend->registerAgent([this](const QString &err) { setError(err); });
		refresh();
		return;
	}
	m_mode.clear();
	m_rules.clear();
	for (int cid : m_open.keys())
		dropCard(cid);
	emit stateChanged();
	emit rulesChanged();
}

void HomeGuard::refresh()
{
	emit stateChanged();
	if (!m_backend->available())
		return;
	m_backend->getMode([this](const QString &mode, const QString &err) {
		setError(err);
		if (err.isEmpty() && mode != m_mode) {
			m_mode = mode;
			emit stateChanged();
		}
	});
	m_backend->getTarget([this](const QString &t, const QString &err) {
		if (err.isEmpty() && t != m_target) {
			m_target = t;
			emit stateChanged();
		}
	});
	reloadRules();
	m_backend->recentEvents(200, [this](const QList<HomeEvent> &events, const QString &err) {
		setError(err);
		if (!err.isEmpty())
			return;
		m_events = events;
		emit eventsChanged();
	});
}

void HomeGuard::reloadRules()
{
	m_backend->listRules([this](const QList<GuardRule> &rules, const QString &err) {
		setError(err);
		if (!err.isEmpty())
			return;
		m_rules = rules;
		emit rulesChanged();
	});
}

void HomeGuard::setMode(const QString &mode)
{
	m_backend->setMode(mode, [this](const QString &err) {
		setError(err);
		refresh();
	});
}

void HomeGuard::removeRule(const QString &id)
{
	m_backend->removeRule(id, [this](const QString &err) {
		setError(err);
		reloadRules();
	});
}

void HomeGuard::addRule(const QString &exe, const QString &pattern, const QString &decision)
{
	m_backend->addRule(exe, pattern, decision, [this](const QString &, const QString &err) {
		setError(err);
		reloadRules();
	});
}

void HomeGuard::handleEvent(const HomeEvent &e)
{
	m_events << e;
	while (m_events.size() > kMaxEvents)
		m_events.removeFirst();
	emit eventsChanged();
	const QString key = guardKey(e.exe, e.name);
	if (e.verdict == QLatin1String("allowed")) {
		if (m_once.contains(key))
			endOnce(key); // the retry went through
		else if (m_once.contains(guardKey(QStringLiteral("*"), e.name)))
			endOnce(guardKey(QStringLiteral("*"), e.name));
		return;
	}
	if (e.verdict != QLatin1String("denied"))
		return; // audit mode: listed only
	m_backend->ackEvent(e.id); // the daemon falls back to audit when denials go unanswered
	const GuardRule *rule = decidingRule(m_rules, e.exe, e.name);
	if (rule && rule->decision == QLatin1String("deny"))
		return; // the owner already said no
	showCard(e);
}

void HomeGuard::showCard(const HomeEvent &e)
{
	const QString key = guardKey(e.exe, e.name);
	for (auto it = m_open.begin(); it != m_open.end(); ++it) {
		if (it->key != key)
			continue;
		it->count += 1;
		it->event = e;
		QVariantMap info = m_cards->info(it.key());
		info.insert(QStringLiteral("count"), it->count);
		m_cards->update(it.key(), QStringLiteral("home"), info);
		m_cards->setHidden(it.key(), false);
		return;
	}
	const QString prefix = suggestPrefix(e.name);
	const QVariantMap info{{QStringLiteral("sentence"), cardSentence(e)},
						   {QStringLiteral("program"), programLabel(e)},
						   {QStringLiteral("exe"), e.exe},
						   {QStringLiteral("exeKnown"), exeKnown(e.exe)},
						   {QStringLiteral("name"), e.name},
						   {QStringLiteral("type"), opLabel(e.op)},
						   {QStringLiteral("prefix"), prefix},
						   {QStringLiteral("temporary"), !prefix.isEmpty()},
						   {QStringLiteral("count"), 1},
						   {QStringLiteral("pid"), e.pid},
						   {QStringLiteral("who"), m_describe ? m_describe(e) : QVariantMap()}};
	const int cid = m_cards->add(QStringLiteral("home"), info,
								 [this](int cid, const QString &action, const QVariant &arg) {
									 if (action != QLatin1String("dismiss"))
										 decide(cid, action, arg.toString());
								 });
	m_open.insert(cid, {e, 1, key});
	QTimer::singleShot(kCardMs, this, [this, cid] {
		if (m_open.contains(cid))
			dropCard(cid);
	});
	emit pendingChanged();
	emit cardShown(cid);
}

void HomeGuard::dropCard(int cid)
{
	m_open.remove(cid);
	m_cards->remove(cid);
	emit pendingChanged();
}

void HomeGuard::reshow(int cid)
{
	m_cards->reshow(cid);
}

void HomeGuard::decide(int cid, const QString &action, const QString &pattern)
{
	if (!m_open.contains(cid))
		return;
	const HomeEvent e = m_open.value(cid).event;
	const QString pat = pattern.isEmpty() ? e.name : pattern;
	const bool known = exeKnown(e.exe);
	if (action == QLatin1String("once")) {
		grantOnce(e);
	} else if (action == QLatin1String("always") || action == QLatin1String("never")) {
		if (!known) {
			setError(QStringLiteral("程序路径未知, 不能按程序记住; 请在命令行用 hx-archguard 加规则"));
			return;
		}
		const QString decision = action == QLatin1String("always") ? QStringLiteral("allow") : QStringLiteral("deny");
		qCInfo(lcGuard).noquote() << "rule" << decision << e.exe << pat;
		addRule(e.exe, pat, decision);
	} else if (action != QLatin1String("deny")) {
		return;
	}
	dropCard(cid);
}

void HomeGuard::grantOnce(const HomeEvent &e)
{
	const QString exe = exeKnown(e.exe) ? e.exe : QStringLiteral("*");
	const QString key = guardKey(exe, e.name);
	if (m_once.contains(key))
		return;
	QString restore;
	for (const GuardRule &r : std::as_const(m_rules))
		if (r.exe == exe && r.pattern == e.name)
			restore = r.decision;
	m_once.insert(key, {QString(), exe, e.name, restore});
	m_backend->addRule(exe, e.name, QStringLiteral("allow"),
					   [this, key, exe, name = e.name, restore](const QString &id, const QString &err) {
						   setError(err);
						   if (!err.isEmpty()) {
							   m_once.remove(key);
							   return;
						   }
						   if (m_once.contains(key)) {
							   m_once[key].id = id;
							   reloadRules();
						   } else if (!restore.isEmpty()) {
							   addRule(exe, name, restore); // ended before the daemon answered
						   } else {
							   removeRule(id);
						   }
					   });
	QTimer::singleShot(kOnceMs, this, [this, key] { endOnce(key); });
}

void HomeGuard::endOnce(const QString &key)
{
	if (!m_once.contains(key))
		return;
	const Once o = m_once.take(key);
	if (!o.restore.isEmpty())
		addRule(o.exe, o.name, o.restore);
	else if (!o.id.isEmpty())
		removeRule(o.id);
}

} // namespace ag
