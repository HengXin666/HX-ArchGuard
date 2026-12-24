// The agent's D-Bus backend against hx-archguard-homed built with a fifo in place of BPF (make -C homed fake),
// on a private dbus-daemon standing in for the system bus: registration keeps enforce on, a denial becomes a
// card and is answered, the card's rule reaches the daemon
#include "core/home_guard.h"
#include "sys/dbus_guard.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

using namespace ag;

namespace {
const QString kTool = QStringLiteral("/usr/bin/touch");
}

class TestDBusGuard : public QObject {
	Q_OBJECT
	QProcess bus, homed;
	QTemporaryDir dir;
	QFile fifo;

	QString effective()
	{
		QDBusInterface i(QStringLiteral("org.hx.ArchGuard1"), QStringLiteral("/org/hx/ArchGuard1"),
						 QStringLiteral("org.hx.ArchGuard1.Home"), QDBusConnection::systemBus());
		const QDBusMessage r = i.call(QStringLiteral("GetEffectiveMode"));
		return r.arguments().value(0).toString();
	}

	void attempt(const QString &name)
	{
		fifo.write(QStringLiteral("mkdir %1 %2\n").arg(name, kTool).toUtf8());
		fifo.flush();
	}

private Q_SLOTS:
	void initTestCase()
	{
		const QString fake = qEnvironmentVariable("HXAG_FAKE_HOMED");
		const QString exe = QStandardPaths::findExecutable(QStringLiteral("dbus-daemon"));
		if (fake.isEmpty() || exe.isEmpty() || !QFile::exists(kTool))
			QSKIP("set HXAG_FAKE_HOMED to the fake daemon (scripts/homed-e2e.sh does)");
		bus.start(exe, {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address=1")});
		QVERIFY(bus.waitForReadyRead(5000));
		const QString address = QString::fromUtf8(bus.readLine()).trimmed();
		qputenv("DBUS_SYSTEM_BUS_ADDRESS", address.toUtf8());

		QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("home")));
		const QString events = dir.filePath(QStringLiteral("events"));
		QCOMPARE(mkfifo(events.toLocal8Bit().constData(), 0600), 0);
		QFile conf(dir.filePath(QStringLiteral("homed.conf")));
		QVERIFY(conf.open(QIODevice::WriteOnly));
		conf.write(QStringLiteral("target = %1\nrules = %2\nmode = enforce\nagent_timeout = 1\n")
					   .arg(dir.filePath(QStringLiteral("home")), dir.filePath(QStringLiteral("rules.json")))
					   .toUtf8());
		conf.close();
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("HG_FAKE_EVENTS"), events);
		homed.setProcessEnvironment(env);
		homed.start(fake, {QStringLiteral("--config"), conf.fileName(), QStringLiteral("--bus-address"), address,
						   QStringLiteral("--no-polkit")});
		QVERIFY(homed.waitForStarted());
		fifo.setFileName(events);
		QVERIFY(fifo.open(QIODevice::WriteOnly));
		QTRY_VERIFY(QDBusConnection::systemBus().interface()->isServiceRegistered(QStringLiteral("org.hx.ArchGuard1")));
	}

	void cleanupTestCase()
	{
		for (QProcess *p : {&homed, &bus}) {
			p->kill();
			p->waitForFinished();
		}
	}

	void denialBecomesAnsweredCardAndRule()
	{
		QCOMPARE(effective(), QStringLiteral("audit")); // no agent yet
		DBusGuardBackend backend;
		CardModel cards;
		HomeGuard guard(&backend, &cards);
		QTRY_COMPARE(guard.mode(), QStringLiteral("enforce"));
		QTRY_COMPARE(effective(), QStringLiteral("enforce"));

		attempt(QStringLiteral(".foo"));
		QTRY_COMPARE(cards.count(), 1);
		const int cid = cards.data(cards.index(0), CardModel::CidRole).toInt();
		QCOMPARE(cards.info(cid).value("name").toString(), QStringLiteral(".foo"));
		QTest::qWait(1500); // past agent_timeout: the answer arrived
		QCOMPARE(effective(), QStringLiteral("enforce"));

		cards.act(cid, QStringLiteral("always"));
		QTRY_COMPARE(guard.rules().size(), 1);
		attempt(QStringLiteral(".foo"));
		QTRY_COMPARE(guard.events().first().toMap().value("verdict").toString(), QStringLiteral("allowed"));
		QCOMPARE(cards.count(), 0);
		QVERIFY(guard.lastError().isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestDBusGuard)
#include "test_dbus_guard.moc"
