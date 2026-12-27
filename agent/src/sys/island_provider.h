// org.hx.Island1.Provider on the session bus as org.hx.Island1.Provider.archguard (docs/island.md):
// HX-Island reads the pending side cards and answers them; every call must come from the island
// itself
#pragma once

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QObject>

namespace ag {

class IslandFeed;

// A few-second notice on the island (org.hx.Island1.Push, urgency 1, no card to answer); nothing
// when no island runs
void pushIslandNotice(const QString &title, const QString &subtitle, const QString &value);

class IslandProvider : public QObject, protected QDBusContext {
	Q_OBJECT
	Q_CLASSINFO("D-Bus Interface", "org.hx.Island1.Provider")
public:
	static constexpr const char *kService = "org.hx.Island1.Provider.archguard";
	static constexpr const char *kPath = "/org/hx/Island1/Provider";

	IslandProvider(IslandFeed *feed, qint64 myUid, QObject *parent = nullptr);
	~IslandProvider() override;
	// false when the session bus is missing or the name is taken (another agent, a --mock run)
	bool start();
	bool registered() const
	{
		return m_registered;
	}

public slots:
	Q_SCRIPTABLE QString Cards();
	Q_SCRIPTABLE void Activate(const QString &cardId, const QString &actionId);
	// proposed contract addition (docs/island.md, 交接): the island reports the local ids it is displaying right now
	Q_SCRIPTABLE void Presented(const QString &cardIdsJson);
	// the island card's input field (contract: input): the text is read from the pipe fd, never
	// sent on the bus
	Q_SCRIPTABLE void Answer(const QString &cardId, const QDBusUnixFileDescriptor &text);

  signals:
	Q_SCRIPTABLE void Changed();
	// not on the bus: the island (caller checks passed) has read these ids / says it displays these ids
	void served(const QStringList &ids);
	void presented(const QStringList &ids);

private:
	bool callerAllowed();

	IslandFeed *m_feed;
	qint64 m_myUid;
	bool m_registered = false;
};

} // namespace ag
