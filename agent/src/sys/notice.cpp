#include "sys/notice.h"

#include "core/log.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <cstddef>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace ag {

bool sdNotify(const QString &state)
{
	QByteArray addr = qgetenv("NOTIFY_SOCKET");
	if (addr.isEmpty())
		return false;
	if (addr.startsWith('@'))
		addr[0] = '\0';
	sockaddr_un sa{};
	sa.sun_family = AF_UNIX;
	if (size_t(addr.size()) >= sizeof(sa.sun_path))
		return false;
	memcpy(sa.sun_path, addr.constData(), size_t(addr.size()));
	const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return false;
	const QByteArray msg = state.toUtf8();
	const socklen_t len = socklen_t(offsetof(sockaddr_un, sun_path) + size_t(addr.size()));
	const bool ok = ::sendto(fd, msg.constData(), size_t(msg.size()), 0, reinterpret_cast<sockaddr *>(&sa), len) >= 0;
	::close(fd);
	if (!ok)
		qCWarning(lcAgent) << "sd_notify failed";
	return ok;
}

void dailyStartNotice(const QString &summary, const QString &body)
{
	QString base = qEnvironmentVariable("XDG_STATE_HOME");
	if (base.isEmpty())
		base = QDir::homePath() + QStringLiteral("/.local/state");
	const QString path = base + QStringLiteral("/hx-archguard/notice");
	const QByteArray today = QDate::currentDate().toString(Qt::ISODate).toLatin1();
	QFile in(path);
	if (in.open(QIODevice::ReadOnly) && in.readAll().trimmed() == today)
		return;
	QDir().mkpath(base + QStringLiteral("/hx-archguard"));
	QSaveFile out(path);
	if (out.open(QIODevice::WriteOnly)) {
		out.write(today + '\n');
		out.commit();
	}
	QDBusMessage m = QDBusMessage::createMethodCall(
		QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
		QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
	m.setArguments({QStringLiteral("HX ArchGuard"), 0u, QStringLiteral("security-high"), summary, body,
					QStringList(), QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("hx-archguard-agent")}},
					8000});
	QDBusConnection::sessionBus().asyncCall(m);
}

} // namespace ag
