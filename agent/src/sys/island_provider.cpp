#include "sys/island_provider.h"

#include "core/island_feed.h"
#include "core/log.h"
#include "core/procinfo.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusReply>
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace ag {

void pushIslandNotice(const QString &title, const QString &subtitle, const QString &value)
{
	QDBusConnection bus = QDBusConnection::sessionBus();
	if (!bus.isConnected())
		return;
	const QJsonObject card{{QStringLiteral("id"), QStringLiteral("archguard-trusted")},
						   {QStringLiteral("kind"), QStringLiteral("approval")},
						   {QStringLiteral("urgency"), 1},
						   {QStringLiteral("title"), title},
						   {QStringLiteral("subtitle"), subtitle},
						   {QStringLiteral("value"), value},
						   {QStringLiteral("icon"), QStringLiteral("shield-check")},
						   {QStringLiteral("ttlMs"), 2500}};
	QDBusMessage m = QDBusMessage::createMethodCall(
		QStringLiteral("org.hx.Island1"), QStringLiteral("/org/hx/Island1"),
		QStringLiteral("org.hx.Island1"), QStringLiteral("Push"));
	m << QString::fromUtf8(QJsonDocument(card).toJson(QJsonDocument::Compact));
	bus.asyncCall(m, 1000); // no island: the call fails quietly
}

IslandProvider::IslandProvider(IslandFeed *feed, qint64 myUid, QObject *parent)
	: QObject(parent), m_feed(feed), m_myUid(myUid)
{
	connect(m_feed, &IslandFeed::changed, this, &IslandProvider::Changed);
}

IslandProvider::~IslandProvider()
{
	if (!m_registered)
		return;
	QDBusConnection bus = QDBusConnection::sessionBus();
	bus.unregisterService(QString::fromLatin1(kService));
	bus.unregisterObject(QString::fromLatin1(kPath));
}

bool IslandProvider::start()
{
	QDBusConnection bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) {
		qCWarning(lcAgent) << "island: no session bus, the HX-Island provider is off";
		return false;
	}
	if (!bus.registerObject(QString::fromLatin1(kPath), this,
							QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
		qCWarning(lcAgent) << "island: cannot export" << kPath;
		return false;
	}
	if (!bus.registerService(QString::fromLatin1(kService))) {
		qCWarning(lcAgent) << "island: bus name" << kService << "is taken, the HX-Island provider is off";
		bus.unregisterObject(QString::fromLatin1(kPath));
		return false;
	}
	m_registered = true;
	qCInfo(lcAgent) << "island: serving" << kService;
	return true;
}

// Same uid, the owner of org.hx.Island1, and /proc/<pid>/exe named hx-island; see docs/island.md
// for the limits
bool IslandProvider::callerAllowed()
{
	if (!calledFromDBus())
		return false;
	QDBusConnectionInterface *bus = connection().interface();
	IslandCaller c;
	c.sender = message().service();
	const QDBusReply<uint> uid = bus->serviceUid(c.sender);
	c.uid = uid.isValid() ? qint64(uid.value()) : -1;
	const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.hx.Island1"));
	c.islandOwner = owner.isValid() ? owner.value() : QString();
	const QDBusReply<uint> pid = bus->servicePid(c.sender);
	if (pid.isValid())
		c.exe = readExe(QString::number(pid.value()));
	const QString why = islandCallerRefusal(c, m_myUid);
	if (why.isEmpty())
		return true;
	qCWarning(lcAgent).noquote() << "island: refused a call:" << why;
	sendErrorReply(QDBusError::AccessDenied, QStringLiteral("only HX-Island may use this provider"));
	return false;
}

QString IslandProvider::Cards()
{
	if (!callerAllowed())
		return {};
	emit served(m_feed->ids());
	return QString::fromUtf8(m_feed->cardsJson());
}

void IslandProvider::Presented(const QString &cardIdsJson)
{
	if (!callerAllowed())
		return;
	QStringList ids;
	for (const QJsonValue &v : QJsonDocument::fromJson(cardIdsJson.toUtf8()).array())
		if (v.isString() && v.toString().size() <= 16)
			ids << v.toString();
	emit presented(ids);
}

// The island wrote the text and closed its end before the call, so a non-blocking read drains it;
// at most 4 KiB
static QByteArray readAnswer(int fd)
{
	QByteArray out;
	if (fd < 0)
		return out;
	::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
	char buf[512];
	while (out.size() < 4096) {
		const ssize_t n = ::read(fd, buf, sizeof buf);
		if (n <= 0)
			break;
		out.append(buf, int(n));
	}
	memset(buf, 0, sizeof buf);
	return out;
}

void IslandProvider::Answer(const QString &cardId, const QDBusUnixFileDescriptor &text)
{
	if (!callerAllowed())
		return;
	QByteArray raw = readAnswer(text.fileDescriptor());
	const auto r = m_feed->answer(cardId, QString::fromUtf8(raw));
	raw.fill('\0');
	qCInfo(lcAgent).noquote() << "island: answer on a card ->"
							  << (r == IslandFeed::Outcome::Done ? "submitted" : "ignored");
}

void IslandProvider::Activate(const QString &cardId, const QString &actionId)
{
	if (!callerAllowed())
		return;
	const auto r = m_feed->activate(cardId, actionId);
	qCInfo(lcAgent).noquote() << "island:" << actionId.left(16) << "on a card ->"
							  << (r == IslandFeed::Outcome::Done	 ? "done"
								  : r == IslandFeed::Outcome::Opened ? "opened ArchGuard's card"
																	 : "ignored");
}

} // namespace ag
