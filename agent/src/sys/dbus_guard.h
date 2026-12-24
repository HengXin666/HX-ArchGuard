// org.hx.ArchGuard1.Home on the system bus; absent daemon = unavailable, the agent runs without the guard
#pragma once

#include "core/guard_backend.h"

#include <QDBusMessage>

class QDBusServiceWatcher;

namespace ag {

class DBusGuardBackend : public GuardBackend {
	Q_OBJECT
public:
	explicit DBusGuardBackend(QObject *parent = nullptr);

	bool available() const override
	{
		return m_up;
	}
	void getMode(Text cb) override;
	void getTarget(Text cb) override;
	void setMode(const QString &mode, Done cb) override;
	void listRules(Rules cb) override;
	void addRule(const QString &exe, const QString &pattern, const QString &decision, Added cb) override;
	void removeRule(const QString &id, Done cb) override;
	void recentEvents(uint limit, Events cb) override;
	void registerAgent(Done cb) override;
	void ackEvent(quint64 id) override;

private Q_SLOTS:
	void onEvent(const QDBusMessage &msg);

private:
	using Reply = std::function<void(const QDBusMessage &reply, const QString &error)>;
	void call(const QString &method, const QVariantList &args, Reply cb, bool interactive = false);
	void setUp(bool up);

	bool m_up = false;
	QDBusServiceWatcher *m_watcher;
};

} // namespace ag
