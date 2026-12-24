#include "core/mock_guard.h"

#include <QDateTime>
#include <utility>

namespace ag {

MockGuardBackend::MockGuardBackend(QObject *parent) : GuardBackend(parent)
{
}

void MockGuardBackend::setAvailable(bool up)
{
	if (m_up == up)
		return;
	m_up = up;
	emit availableChanged(up);
}

void MockGuardBackend::getMode(Text cb)
{
	cb(m_up ? mode : QString(), m_up ? QString() : QStringLiteral("not running"));
}

void MockGuardBackend::getTarget(Text cb)
{
	cb(target, QString());
}

void MockGuardBackend::setMode(const QString &m, Done cb)
{
	if (!failNext.isEmpty())
		return cb(std::exchange(failNext, QString()));
	mode = m;
	cb(QString());
}

void MockGuardBackend::listRules(Rules cb)
{
	cb(rules, QString());
}

void MockGuardBackend::addRule(const QString &exe, const QString &pattern, const QString &decision,
							   Added cb)
{
	if (!failNext.isEmpty())
		return cb(QString(), std::exchange(failNext, QString()));
	for (GuardRule &r : rules) {
		if (r.exe == exe && r.pattern == pattern) {
			r.decision = decision;
			return cb(r.id, QString());
		}
	}
	const QString id = QStringLiteral("r%1").arg(m_nextRule++);
	rules << GuardRule{id, exe, pattern, decision};
	cb(id, QString());
}

void MockGuardBackend::removeRule(const QString &id, Done cb)
{
	if (!failNext.isEmpty())
		return cb(std::exchange(failNext, QString()));
	const auto n = rules.removeIf([&](const GuardRule &r) { return r.id == id; });
	cb(n ? QString() : QStringLiteral("no such rule"));
}

void MockGuardBackend::recentEvents(uint limit, Events cb)
{
	cb(history.mid(qMax(0, int(history.size()) - int(limit))), QString());
}

void MockGuardBackend::registerAgent(Done cb)
{
	if (!failNext.isEmpty())
		return cb(std::exchange(failNext, QString()));
	registrations += 1;
	cb(QString());
}

void MockGuardBackend::ackEvent(quint64 id)
{
	acked << id;
}

QString MockGuardBackend::attempt(const QString &exe, const QString &comm, const QString &op,
								  const QString &name, quint64 timeUsec)
{
	const GuardRule *r = decidingRule(rules, exe, name);
	QString verdict = QStringLiteral("allowed");
	if (!r || r->decision == QLatin1String("deny"))
		verdict = mode == QLatin1String("enforce") ? QStringLiteral("denied") : QStringLiteral("would-deny");
	HomeEvent e;
	e.id = m_nextEvent++;
	e.op = op;
	e.name = name;
	e.pid = 4000 + quint32(e.id);
	e.uid = 1000;
	e.exe = exe;
	e.comm = comm;
	e.verdict = verdict;
	e.timeUsec = timeUsec ? timeUsec : quint64(QDateTime::currentMSecsSinceEpoch()) * 1000;
	history << e;
	emit event(e);
	return verdict;
}

} // namespace ag
