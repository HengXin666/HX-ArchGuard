// The HX-UI-Qt notice handoff to HX-Island (docs/island.md, 交接): while the island runs and has a side card, the
// floating card stays away. Presence = org.hx.Island1 has an owner on the session bus and our provider is
// registered. Acknowledgement = the island (caller checks passed) read Cards() containing the card, or, with an
// island that lists "presented" in org.hx.Island1.Features(), reported it with Provider.Presented. No answer in
// 300 ms (the host's handoffTimeout) and the floating card shows.
#pragma once

#include <notice/notice_handoff.h>

#include <QSet>
#include <QStringList>

class QDBusServiceWatcher;

namespace ag {

class IslandProvider;

class IslandHandoff : public hxui::NoticeHandoff {
	Q_OBJECT
public:
	explicit IslandHandoff(QObject *parent = nullptr);
	// watch org.hx.Island1 on the session bus and listen to the provider's verified reads
	void start(IslandProvider *provider);

	bool available() const override
	{
		return m_providerUp && m_islandUp;
	}
	void offer(const QString &key, const QVariantMap &notice) override;
	void withdraw(const QString &key) override;

	// inputs, public for tests
	void setProviderUp(bool up);
	void setIslandUp(bool up);
	void setPresentedMode(bool on)
	{
		m_presentedMode = on;
	}
	bool presentedMode() const
	{
		return m_presentedMode;
	}
	bool islandInput() const
	{
		return m_input;
	}
	void onServed(const QStringList &ids);
	void onPresented(const QStringList &ids);

  signals:
	// the island answers requests itself (Features() lists "input"); false when it goes away
	void islandInputChanged(bool on);

  private:
	void setInput(bool on);
	void ackFrom(const QStringList &ids);
	void askFeatures();

	bool m_providerUp = false;
	bool m_islandUp = false;
	bool m_presentedMode = false;
	bool m_input = false;
	QSet<QString> m_pending;
	QStringList m_last; // the ids of the island's latest acknowledgement (an offer can land just after it)
	QDBusServiceWatcher *m_watcher = nullptr;
};

} // namespace ag
