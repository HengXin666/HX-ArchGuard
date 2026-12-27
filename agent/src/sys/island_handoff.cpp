#include "sys/island_handoff.h"

#include "core/log.h"
#include "sys/island_provider.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>

namespace ag {
namespace {
const QString kIsland = QStringLiteral("org.hx.Island1");
const QString kIslandPath = QStringLiteral("/org/hx/Island1");
const QString kPresented = QStringLiteral("presented");
const QString kInput = QStringLiteral("input");
} // namespace

IslandHandoff::IslandHandoff(QObject *parent) : hxui::NoticeHandoff(parent)
{
}

void IslandHandoff::start(IslandProvider *provider)
{
	if (provider) {
		connect(provider, &IslandProvider::served, this, &IslandHandoff::onServed);
		connect(provider, &IslandProvider::presented, this, &IslandHandoff::onPresented);
		setProviderUp(provider->registered());
	}
	QDBusConnection bus = QDBusConnection::sessionBus();
	if (!bus.isConnected())
		return;
	m_watcher = new QDBusServiceWatcher(kIsland, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
	connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
			[this](const QString &, const QString &, const QString &owner) {
				setIslandUp(!owner.isEmpty());
				if (!owner.isEmpty())
					askFeatures();
			});
	const QDBusReply<bool> has = bus.interface()->isServiceRegistered(kIsland);
	setIslandUp(has.isValid() && has.value());
	if (m_islandUp)
		askFeatures();
}

// An island that implements the proposed Features() / Presented pair acknowledges only what it really displays;
// any other island (today's) acknowledges by reading Cards()
void IslandHandoff::askFeatures()
{
	m_presentedMode = false;
	auto msg = QDBusMessage::createMethodCall(kIsland, kIslandPath, kIsland, QStringLiteral("Features"));
	auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 300), this);
	connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
		call->deleteLater();
		const QDBusPendingReply<QStringList> reply = *call;
		m_presentedMode = reply.isValid() && reply.value().contains(kPresented);
		qCInfo(lcAgent) << "island: acknowledges cards by" << (m_presentedMode ? "Presented" : "reading Cards()");
		setInput(m_islandUp && reply.isValid() && reply.value().contains(kInput));
	});
}

void IslandHandoff::setProviderUp(bool up)
{
	if (m_providerUp == up)
		return;
	const bool was = available();
	m_providerUp = up;
	if (was != available())
		emit availableChanged();
}

void IslandHandoff::setIslandUp(bool up)
{
	if (m_islandUp == up)
		return;
	const bool was = available();
	m_islandUp = up;
	if (!up) {
		m_pending.clear();
		m_last.clear();
		setInput(false);
	}
	if (was != available()) {
		qCInfo(lcAgent) << "island:" << (available() ? "present, cards go to the island first" : "gone, cards float");
		emit availableChanged();
	}
}

void IslandHandoff::setInput(bool on)
{
	if (m_input == on)
		return;
	m_input = on;
	qCInfo(lcAgent) << "island:"
					<< (on ? "answers requests itself (approve and password on the island)"
						   : "does not take input, passwords go to ArchGuard's card");
	emit islandInputChanged(on);
}

void IslandHandoff::offer(const QString &key, const QVariantMap &)
{
	if (m_last.contains(key)) {
		emit accepted(key); // the island already read it
		return;
	}
	m_pending.insert(key);
}

void IslandHandoff::withdraw(const QString &key)
{
	m_pending.remove(key); // the island drops the card on its next Cards() read, after Changed()
}

void IslandHandoff::onServed(const QStringList &ids)
{
	if (!m_presentedMode)
		ackFrom(ids);
}

void IslandHandoff::onPresented(const QStringList &ids)
{
	m_presentedMode = true;
	ackFrom(ids);
}

void IslandHandoff::ackFrom(const QStringList &ids)
{
	m_last = ids;
	for (const QString &id : ids)
		if (m_pending.remove(id))
			emit accepted(id);
}

} // namespace ag
