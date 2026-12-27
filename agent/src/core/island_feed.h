// The side cards as HX-Island cards (org.hx.Island1.Provider, docs/island.md): Cards() JSON, and
// Activate() routed through CardModel::act, the call the card buttons make. QtCore only; the bus
// side is sys/island_provider.
#pragma once

#include "core/card_model.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>

namespace ag {

// Who called the provider, as the session bus reports it
struct IslandCaller {
	qint64 uid = -1;
	QString sender;		 // unique name of the caller
	QString islandOwner; // unique name owning org.hx.Island1, empty when nobody does
	QString exe;		 // /proc/<pid>/exe of the caller
};

// Empty when the caller may use the provider: the agent's own uid, the current owner of
// org.hx.Island1 and an executable named hx-island. Otherwise a short reason for the log (no ids,
// no paths).
QString islandCallerRefusal(const IslandCaller &c, qint64 myUid);

class IslandFeed : public QObject {
	Q_OBJECT
public:
	enum class Outcome { Done, Opened, Ignored };

	explicit IslandFeed(CardModel *cards, QObject *parent = nullptr);

	// JSON array of the island cards, rebuilt only when the side cards change
	QByteArray cardsJson() const
	{
		return m_json;
	}
	// the local ids (c<cid>) in cardsJson(), for the notice handoff: a verified Cards() read hands these to the island
	QStringList ids() const
	{
		return m_ids;
	}
	static QString localIdOf(int cid);
	// allow approves only what the side card's own 允许 would approve without a password typed here
	// and that is not high risk; everything else only brings ArchGuard's card up
	Outcome activate(const QString &localId, const QString &actionId);

	// one side card as an island card; empty for kinds the island does not show
	static QJsonObject cardFor(int cid, const QString &kind, const QVariantMap &info, qint64 updatedAt);
	// whether the island may offer allow for this side card
	static bool allowFromIsland(const QString &kind, const QVariantMap &info);

signals:
	void changed();

private:
	void rebuild();

	CardModel *m_cards;
	QHash<int, qint64> m_since; // cid -> first seen, the card's updatedAt
	QByteArray m_json = "[]";
	QStringList m_ids;
};

} // namespace ag
