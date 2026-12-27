#include "sys/session_lookup.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>

namespace ag {
namespace {

const QString kLogin1 = QStringLiteral("org.freedesktop.login1");

QVariant call(const QString &path, const QString &iface, const QString &method, const QVariantList &args,
			  QString *error)
{
	QDBusMessage m = QDBusMessage::createMethodCall(kLogin1, path, iface, method);
	m.setArguments(args);
	const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
	if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
		if (error)
			*error = r.errorMessage();
		return {};
	}
	return r.arguments().first();
}

QVariant property(const QString &path, const QString &iface, const QString &name, QString *error)
{
	const QVariant v = call(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
							{iface, name}, error);
	return v.value<QDBusVariant>().variant();
}

} // namespace

QString findGraphicalSession(uint uid, QString *error)
{
	const QString env = qEnvironmentVariable("XDG_SESSION_ID");
	if (!env.isEmpty())
		return env;
	const QVariant user = call(QStringLiteral("/org/freedesktop/login1"), kLogin1 + QStringLiteral(".Manager"),
							   QStringLiteral("GetUser"), {QVariant::fromValue(uid)}, error);
	const QString userPath = user.value<QDBusObjectPath>().path();
	if (!userPath.isEmpty()) {
		const QVariant display = property(userPath, kLogin1 + QStringLiteral(".User"),
										  QStringLiteral("Display"), error);
		const QDBusArgument arg = display.value<QDBusArgument>();
		QString sid;
		QDBusObjectPath spath;
		arg.beginStructure();
		arg >> sid >> spath;
		arg.endStructure();
		if (!sid.isEmpty())
			return sid;
	}
	const QVariant list = call(QStringLiteral("/org/freedesktop/login1"), kLogin1 + QStringLiteral(".Manager"),
							   QStringLiteral("ListSessions"), {}, error);
	const QDBusArgument arg = list.value<QDBusArgument>();
	arg.beginArray();
	while (!arg.atEnd()) {
		QString sid, name, seat;
		uint suid = 0;
		QDBusObjectPath path;
		arg.beginStructure();
		arg >> sid >> suid >> name >> seat >> path;
		arg.endStructure();
		if (suid != uid)
			continue;
		const QString type =
			property(path.path(), kLogin1 + QStringLiteral(".Session"), QStringLiteral("Type"), nullptr).toString();
		const bool active =
			property(path.path(), kLogin1 + QStringLiteral(".Session"), QStringLiteral("Active"), nullptr).toBool();
		if (active && (type == QLatin1String("wayland") || type == QLatin1String("x11")))
			return sid;
	}
	arg.endArray();
	if (error && error->isEmpty())
		*error = QStringLiteral("no graphical session for this user (XDG_SESSION_ID / logind)");
	return {};
}

bool sessionIsActiveLocal(const QString &sid)
{
	if (sid.isEmpty())
		return false;
	const QVariant path =
		call(QStringLiteral("/org/freedesktop/login1"), kLogin1 + QStringLiteral(".Manager"),
			 QStringLiteral("GetSession"), {sid}, nullptr);
	const QString p = path.value<QDBusObjectPath>().path();
	if (p.isEmpty())
		return false;
	const QString iface = kLogin1 + QStringLiteral(".Session");
	return property(p, iface, QStringLiteral("Active"), nullptr).toBool() &&
		   !property(p, iface, QStringLiteral("Remote"), nullptr).toBool();
}

} // namespace ag
