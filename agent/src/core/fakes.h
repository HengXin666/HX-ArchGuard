// Fake polkit session, scheduler and sinks for tests and the mock / screenshot mode
#pragma once

#include "core/controller_types.h"

#include <QMap>
#include <QObject>
#include <QTimer>
#include <map>
#include <memory>
#include <vector>

namespace ag {

// What a FakeSession did, kept after the session object is gone
struct FakeSessionLog {
	QString cookie;
	QStringList responses;
	bool cancelled = false;
};

// Succeeds when the response equals `correct`; `prompts` > 1 asks for a second code
class FakeSession : public AuthSession {
public:
	FakeSession(SessionHandlers h, QString correct, int prompts, std::shared_ptr<FakeSessionLog> log);
	void initiate() override;
	void response(const QString &text) override;
	void cancel() override;

private:
	SessionHandlers m_h;
	QString m_correct;
	int m_promptsLeft;
	bool m_done = false;
	std::shared_ptr<FakeSessionLog> m_log;
};

struct FakeSessions {
	QString correct = QStringLiteral("pw");
	int prompts = 1;
	std::vector<std::shared_ptr<FakeSessionLog>> created;
	SessionFactory factory();
};

// Time moves only through advance()
class ManualScheduler : public Scheduler {
public:
	int callLater(int ms, std::function<void()> fn) override;
	void cancel(int id) override;
	void advance(int ms);

private:
	struct T {
		qint64 due;
		std::function<void()> fn;
	};
	qint64 m_now = 0;
	int m_next = 1;
	std::map<int, T> m_timers;
};

// Real timers for the running app and mock mode
class QtScheduler : public QObject, public Scheduler {
public:
	using QObject::QObject;
	int callLater(int ms, std::function<void()> fn) override;
	void cancel(int id) override;

private:
	int m_next = 1;
	QMap<int, QTimer *> m_timers;
};

class RecordingCards : public RequestSink {
public:
	int show(const RequestView &view) override;
	void close(int handle) override;
	void info(const QString &title, const QString &body) override;

	QMap<int, RequestView> shown;
	QList<int> history;
	QList<QPair<QString, QString>> infos;

private:
	int m_next = 1;
};

class ScriptedPrompter : public Prompter {
public:
	void ask(const QString &pid, const PromptView &view, PromptCallback cb) override;
	void close(const QString &pid) override;
	void answer(const QString &pid, std::optional<QString> password, bool remember = true);

	QMap<QString, QPair<PromptView, PromptCallback>> asks;
};

class RecordingPending : public PendingSink {
public:
	void update(const QList<PendingView> &items) override
	{
		this->items = items;
	}
	QList<PendingView> items;
};

} // namespace ag
