// org.hx.Island1.Provider on the session bus as org.hx.Island1.Provider.archguard (docs/island.md):
// HX-Island reads the pending side cards and answers them; every call must come from the island
// itself
#pragma once

#include <QDBusContext>
#include <QObject>

namespace ag {

class IslandFeed;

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

public slots:
	Q_SCRIPTABLE QString Cards();
	Q_SCRIPTABLE void Activate(const QString &cardId, const QString &actionId);

signals:
	Q_SCRIPTABLE void Changed();

private:
	bool callerAllowed();

	IslandFeed *m_feed;
	qint64 m_myUid;
	bool m_registered = false;
};

} // namespace ag
