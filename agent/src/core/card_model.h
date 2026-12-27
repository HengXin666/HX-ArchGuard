// The side cards: one row per card, stable while it lives so a typed password survives updates.
// hidden: closed by the user (the request stays in the tray); parked: HX-Island shows it, so the floating stack
// leaves it out (set by ui/card_notices from the notice host)
#pragma once

#include <QAbstractListModel>
#include <QVariantMap>
#include <functional>

namespace ag {

class CardModel : public QAbstractListModel {
	Q_OBJECT
	Q_PROPERTY(int count READ count NOTIFY changed)
	Q_PROPERTY(int visibleCount READ visibleCount NOTIFY changed)
public:
	enum Role { CidRole = Qt::UserRole + 1, KindRole, InfoRole, HiddenRole, ParkedRole };
	// action: what the card's button asked for; dismiss means the card was closed, not denied
	using Handler = std::function<void(int cid, const QString &action, const QVariant &arg)>;

	using QAbstractListModel::QAbstractListModel;
	int rowCount(const QModelIndex &parent = {}) const override;
	QVariant data(const QModelIndex &index, int role) const override;
	QHash<int, QByteArray> roleNames() const override;

	int add(const QString &kind, const QVariantMap &info, Handler handler);
	void update(int cid, const QString &kind, const QVariantMap &info);
	void setHidden(int cid, bool hidden);
	void setParked(int cid, bool parked);
	void remove(int cid);
	bool contains(int cid) const;
	QString kind(int cid) const;
	QVariantMap info(int cid) const;
	bool isHidden(int cid) const;
	bool isParked(int cid) const;
	int count() const
	{
		return int(m_cards.size());
	}
	int visibleCount() const;

	Q_INVOKABLE void act(int cid, const QString &action, const QVariant &arg = {});
	Q_INVOKABLE void dismiss(int cid);
	Q_INVOKABLE void reshow(int cid);
	Q_INVOKABLE void reshowAll();

signals:
	void changed();
	void cardAdded(int cid);
	// someone asked to see this card (tray, island "open", a password prompt): bring it up even if parked
	void reshowRequested(int cid);

private:
	struct Card {
		int cid;
		QString kind;
		QVariantMap info;
		bool hidden = false;
		Handler handler;
		bool parked = false;
	};
	int rowOf(int cid) const;

	QList<Card> m_cards;
	int m_next = 1;
};

} // namespace ag
