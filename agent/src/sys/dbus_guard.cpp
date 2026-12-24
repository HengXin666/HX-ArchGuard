#include "sys/dbus_guard.h"

#include "core/log.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace ag {
namespace {

const QString kService = QStringLiteral("org.hx.ArchGuard1");
const QString kPath = QStringLiteral("/org/hx/ArchGuard1");
const QString kIface = QStringLiteral("org.hx.ArchGuard1.Home");

HomeEvent readEvent(const QDBusArgument &a)
{
	HomeEvent e;
	qulonglong id = 0, t = 0;
	a.beginStructure();
	a >> id >> e.op >> e.name >> e.pid >> e.uid >> e.exe >> e.comm >> e.verdict >> t;
	a.endStructure();
	e.id = id;
	e.timeUsec = t;
	return e;
}

} // namespace

DBusGuardBackend::DBusGuardBackend(QObject *parent)
	: GuardBackend(parent),
	  m_watcher(new QDBusServiceWatcher(kService, QDBusConnection::systemBus(),
										QDBusServiceWatcher::WatchForOwnerChange, this))
{
	QDBusConnection bus = QDBusConnection::systemBus();
	connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
			[this](const QString &, const QString &, const QString &owner) { setUp(!owner.isEmpty()); });
	bus.connect(kService, kPath, kIface, QStringLiteral("Event"), this, SLOT(onEvent(QDBusMessage)));
	if (bus.isConnected() && bus.interface())
		m_up = bus.interface()->isServiceRegistered(kService).value();
	qCInfo(lcGuard) << "home guard daemon" << (m_up ? "present" : "absent");
}

void DBusGuardBackend::setUp(bool up)
{
	if (m_up == up)
		return;
	m_up = up;
	qCInfo(lcGuard) << "home guard daemon" << (up ? "appeared" : "went away");
	emit availableChanged(up);
}

void DBusGuardBackend::call(const QString &method, const QVariantList &args, Reply cb, bool interactive)
{
	QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
	m.setArguments(args);
	m.setInteractiveAuthorizationAllowed(interactive);
	auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 30000), this);
	connect(w, &QDBusPendingCallWatcher::finished, this, [cb = std::move(cb)](QDBusPendingCallWatcher *w) {
		w->deleteLater();
		const QDBusMessage r = w->reply();
		if (r.type() == QDBusMessage::ErrorMessage)
			cb(r, r.errorMessage().isEmpty() ? r.errorName() : r.errorMessage());
		else
			cb(r, QString());
	});
}

void DBusGuardBackend::getMode(Text cb)
{
	call(QStringLiteral("GetMode"), {}, [cb](const QDBusMessage &r, const QString &err) {
		cb(err.isEmpty() ? r.arguments().value(0).toString() : QString(), err);
	});
}

void DBusGuardBackend::getTarget(Text cb)
{
	call(QStringLiteral("GetTarget"), {}, [cb](const QDBusMessage &r, const QString &err) {
		cb(err.isEmpty() ? r.arguments().value(0).toString() : QString(), err);
	});
}

void DBusGuardBackend::setMode(const QString &mode, Done cb)
{
	call(QStringLiteral("SetMode"), {mode}, [cb](const QDBusMessage &, const QString &err) { cb(err); }, true);
}

void DBusGuardBackend::listRules(Rules cb)
{
	call(QStringLiteral("ListRules"), {}, [cb](const QDBusMessage &r, const QString &err) {
		QList<GuardRule> out;
		if (err.isEmpty()) {
			const QDBusArgument a = r.arguments().value(0).value<QDBusArgument>();
			a.beginArray();
			while (!a.atEnd()) {
				GuardRule g;
				a.beginStructure();
				a >> g.id >> g.exe >> g.pattern >> g.decision;
				a.endStructure();
				out << g;
			}
			a.endArray();
		}
		cb(out, err);
	});
}

void DBusGuardBackend::addRule(const QString &exe, const QString &pattern, const QString &decision, Added cb)
{
	call(
		QStringLiteral("AddRule"), {exe, pattern, decision},
		[cb](const QDBusMessage &r, const QString &err) {
			cb(err.isEmpty() ? r.arguments().value(0).toString() : QString(), err);
		},
		true);
}

void DBusGuardBackend::removeRule(const QString &id, Done cb)
{
	call(QStringLiteral("RemoveRule"), {id}, [cb](const QDBusMessage &, const QString &err) { cb(err); }, true);
}

void DBusGuardBackend::recentEvents(uint limit, Events cb)
{
	call(QStringLiteral("RecentEvents"), {QVariant::fromValue(limit)},
		 [cb](const QDBusMessage &r, const QString &err) {
			 QList<HomeEvent> out;
			 if (err.isEmpty()) {
				 const QDBusArgument a = r.arguments().value(0).value<QDBusArgument>();
				 a.beginArray();
				 while (!a.atEnd())
					 out << readEvent(a);
				 a.endArray();
			 }
			 cb(out, err);
		 });
}

void DBusGuardBackend::registerAgent(Done cb)
{
	call(QStringLiteral("RegisterAgent"), {}, [cb](const QDBusMessage &, const QString &err) { cb(err); });
}

void DBusGuardBackend::ackEvent(quint64 id)
{
	call(QStringLiteral("AckEvent"), {QVariant::fromValue<qulonglong>(id)}, [](const QDBusMessage &, const QString &err) {
		if (!err.isEmpty())
			qCWarning(lcGuard).noquote() << "AckEvent:" << err;
	});
}

void DBusGuardBackend::onEvent(const QDBusMessage &msg)
{
	const QVariantList a = msg.arguments();
	if (a.size() < 9)
		return;
	HomeEvent e;
	e.id = a.at(0).toULongLong();
	e.op = a.at(1).toString();
	e.name = a.at(2).toString();
	e.pid = a.at(3).toUInt();
	e.uid = a.at(4).toUInt();
	e.exe = a.at(5).toString();
	e.comm = a.at(6).toString();
	e.verdict = a.at(7).toString();
	e.timeUsec = a.at(8).toULongLong();
	setUp(true);
	emit event(e);
}

} // namespace ag
