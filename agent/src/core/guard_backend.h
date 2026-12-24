// The home-guard daemon as the agent sees it: system D-Bus in the app, in memory for tests and mock mode
#pragma once

#include "core/guard_logic.h"

#include <QObject>
#include <functional>

namespace ag {

class GuardBackend : public QObject {
	Q_OBJECT
public:
	using Done = std::function<void(const QString &error)>;
	using Added = std::function<void(const QString &id, const QString &error)>;
	using Rules = std::function<void(const QList<GuardRule> &rules, const QString &error)>;
	using Events = std::function<void(const QList<HomeEvent> &events, const QString &error)>;
	using Text = std::function<void(const QString &value, const QString &error)>;

	using QObject::QObject;
	virtual bool available() const = 0;
	// every call is asynchronous: a change may go through polkit, which may call back into this process
	virtual void getMode(Text cb) = 0;
	virtual void getTarget(Text cb) = 0;
	virtual void setMode(const QString &mode, Done cb) = 0;
	virtual void listRules(Rules cb) = 0;
	virtual void addRule(const QString &exe, const QString &pattern, const QString &decision, Added cb) = 0;
	virtual void removeRule(const QString &id, Done cb) = 0;
	virtual void recentEvents(uint limit, Events cb) = 0;
	// enforce blocks only while an agent is registered and answers each denied event in time
	virtual void registerAgent(Done cb) = 0;
	virtual void ackEvent(quint64 id) = 0;

signals:
	void availableChanged(bool available);
	void event(const ag::HomeEvent &e);
};

} // namespace ag
