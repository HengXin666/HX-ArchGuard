// CancelTap against a private dbus-daemon standing in for the system bus: it must report the cookie of every
// CancelAuthentication polkitd sends the agent object, in order, and nothing else
#include <gio/gio.h> // before Qt: GDBusInterfaceInfo has a member named signals

#include "sys/cancel_tap.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTest>

namespace {

struct Bus {
	QProcess daemon;
	QString address;
};

GDBusConnection *client(const QString &address)
{
	return g_dbus_connection_new_for_address_sync(
		address.toUtf8().constData(),
		GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
							 G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
		nullptr, nullptr, nullptr);
}

void call(GDBusConnection *c, const char *dest, const char *path, const char *iface, const char *member,
		  const char *cookie)
{
	// the agent registered no object in the test, so the reply is an error; the tap has already seen the call
	GVariant *r = g_dbus_connection_call_sync(c, dest, path, iface, member, g_variant_new("(s)", cookie), nullptr,
											  G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
	if (r)
		g_variant_unref(r);
}

} // namespace

class TestCancelTap : public QObject {
	Q_OBJECT
	Bus bus;

private Q_SLOTS:
	void initTestCase()
	{
		const QString exe = QStandardPaths::findExecutable(QStringLiteral("dbus-daemon"));
		if (exe.isEmpty())
			QSKIP("dbus-daemon not installed");
		bus.daemon.start(exe, {QStringLiteral("--session"), QStringLiteral("--nofork"),
							   QStringLiteral("--print-address=1")});
		QVERIFY(bus.daemon.waitForReadyRead(5000));
		bus.address = QString::fromUtf8(bus.daemon.readLine()).trimmed();
		QVERIFY(!bus.address.isEmpty());
		// the tap, like polkit-agent-1, takes the shared system bus connection
		qputenv("DBUS_SYSTEM_BUS_ADDRESS", bus.address.toUtf8());
	}

	void cleanupTestCase()
	{
		bus.daemon.kill();
		bus.daemon.waitForFinished();
	}

	void reportsCancelledCookiesInOrder()
	{
		ag::CancelTap tap;
		QString error;
		QVERIFY2(tap.install(QStringLiteral("/org/hx/ArchGuardAgent"), &error), qPrintable(error));
		GDBusConnection *agentBus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
		QVERIFY(agentBus);
		const char *me = g_dbus_connection_get_unique_name(agentBus);
		GDBusConnection *polkitd = client(bus.address);
		QVERIFY(polkitd);

		const char *iface = "org.freedesktop.PolicyKit1.AuthenticationAgent";
		call(polkitd, me, "/org/hx/ArchGuardAgent", iface, "CancelAuthentication", "cookie-b");
		call(polkitd, me, "/org/other", iface, "CancelAuthentication", "other-path");
		call(polkitd, me, "/org/hx/ArchGuardAgent", iface, "BeginAuthentication", "not-a-cancel");
		call(polkitd, me, "/org/hx/ArchGuardAgent", iface, "CancelAuthentication", "cookie-a");

		QCOMPARE(tap.take(), QStringList({QStringLiteral("cookie-b"), QStringLiteral("cookie-a")}));
		QCOMPARE(tap.take(), QStringList());
		g_object_unref(polkitd);
		g_object_unref(agentBus);
	}
};

QTEST_GUILESS_MAIN(TestCancelTap)
#include "test_cancel_tap.moc"
