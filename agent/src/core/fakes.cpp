#include "core/fakes.h"

namespace ag {

FakeSession::FakeSession(SessionHandlers h, QString correct, int prompts,
						 std::shared_ptr<FakeSessionLog> log)
	: m_h(std::move(h)), m_correct(std::move(correct)), m_promptsLeft(prompts), m_log(std::move(log))
{
}

void FakeSession::initiate()
{
	m_h.request(QStringLiteral("Password: "), false);
}

void FakeSession::response(const QString &text)
{
	if (m_done || m_log->cancelled)
		return;
	m_log->responses << text;
	if (text != m_correct) {
		m_done = true;
		m_h.showError(QStringLiteral("Authentication failure"));
		m_h.completed(false);
		return;
	}
	if (--m_promptsLeft > 0) {
		m_h.request(QStringLiteral("Verification code: "), false);
		return;
	}
	m_done = true;
	m_h.completed(true);
}

void FakeSession::cancel()
{
	m_log->cancelled = true;
}

SessionFactory FakeSessions::factory()
{
	return [this](const Identity &, const QString &cookie, SessionHandlers h) {
		auto log = std::make_shared<FakeSessionLog>();
		log->cookie = cookie;
		created.push_back(log);
		return std::make_unique<FakeSession>(std::move(h), correct, prompts, log);
	};
}

int ManualScheduler::callLater(int ms, std::function<void()> fn)
{
	const int id = m_next++;
	m_timers[id] = {m_now + ms, std::move(fn)};
	return id;
}

void ManualScheduler::cancel(int id)
{
	m_timers.erase(id);
}

void ManualScheduler::advance(int ms)
{
	m_now += ms;
	while (true) {
		auto due = m_timers.end();
		for (auto it = m_timers.begin(); it != m_timers.end(); ++it)
			if (it->second.due <= m_now && (due == m_timers.end() || it->second.due < due->second.due))
				due = it;
		if (due == m_timers.end())
			return;
		auto fn = std::move(due->second.fn);
		m_timers.erase(due);
		fn();
	}
}

int QtScheduler::callLater(int ms, std::function<void()> fn)
{
	const int id = m_next++;
	auto *t = new QTimer(this);
	t->setSingleShot(true);
	connect(t, &QTimer::timeout, this, [this, id, fn = std::move(fn)] {
		if (QTimer *timer = m_timers.take(id))
			timer->deleteLater();
		fn();
	});
	m_timers.insert(id, t);
	t->start(ms);
	return id;
}

void QtScheduler::cancel(int id)
{
	if (QTimer *t = m_timers.take(id)) {
		t->stop();
		t->deleteLater();
	}
}

int RecordingCards::show(const RequestView &view)
{
	const int h = m_next++;
	shown.insert(h, view);
	history << h;
	return h;
}

void RecordingCards::close(int handle)
{
	shown.remove(handle);
}

void RecordingCards::info(const QString &title, const QString &body)
{
	infos << qMakePair(title, body);
}

void ScriptedPrompter::ask(const QString &pid, const PromptView &view, PromptCallback cb)
{
	asks.insert(pid, qMakePair(view, std::move(cb)));
}

void ScriptedPrompter::close(const QString &pid)
{
	asks.remove(pid);
}

void ScriptedPrompter::answer(const QString &pid, std::optional<QString> password, bool remember)
{
	const PromptCallback cb = asks.take(pid).second;
	if (cb)
		cb(std::move(password), remember);
}

} // namespace ag
