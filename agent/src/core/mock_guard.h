// In-memory home-guard daemon with the daemon's verdict rules, for tests and the mock / screenshot mode
#pragma once

#include "core/guard_backend.h"

namespace ag {

class MockGuardBackend : public GuardBackend {
	Q_OBJECT
public:
	explicit MockGuardBackend(QObject *parent = nullptr);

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

	void setAvailable(bool up);
	// an attempt to create `name` in the target directory; returns the verdict it got
	QString attempt(const QString &exe, const QString &comm, const QString &op, const QString &name,
					quint64 timeUsec = 0);

	QString mode = QStringLiteral("audit");
	QString target = QStringLiteral("/home/hx");
	QList<GuardRule> rules;
	QList<HomeEvent> history;
	QString failNext; // the next change fails with this error
	int registrations = 0;
	QList<quint64> acked;

private:
	bool m_up = true;
	quint64 m_nextEvent = 1;
	int m_nextRule = 1;
};

} // namespace ag
