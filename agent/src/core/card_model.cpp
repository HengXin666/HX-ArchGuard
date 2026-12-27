#include "core/card_model.h"

namespace ag {

int CardModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : int(m_cards.size());
}

QVariant CardModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() >= m_cards.size())
		return {};
	const Card &c = m_cards.at(index.row());
	switch (role) {
	case CidRole: return c.cid;
	case KindRole: return c.kind;
	case InfoRole: return c.info;
	case HiddenRole: return c.hidden;
	case ParkedRole: return c.parked;
	default: return {};
	}
}

QHash<int, QByteArray> CardModel::roleNames() const
{
	return {{CidRole, "cid"}, {KindRole, "kind"}, {InfoRole, "info"}, {HiddenRole, "hidden"}, {ParkedRole, "parked"}};
}

int CardModel::rowOf(int cid) const
{
	for (int i = 0; i < m_cards.size(); ++i)
		if (m_cards.at(i).cid == cid)
			return i;
	return -1;
}

int CardModel::add(const QString &kind, const QVariantMap &info, Handler handler)
{
	const int cid = m_next++;
	beginInsertRows({}, int(m_cards.size()), int(m_cards.size()));
	m_cards.append({cid, kind, info, false, std::move(handler)});
	endInsertRows();
	emit changed();
	emit cardAdded(cid);
	return cid;
}

void CardModel::update(int cid, const QString &kind, const QVariantMap &info)
{
	const int row = rowOf(cid);
	if (row < 0)
		return;
	m_cards[row].kind = kind;
	m_cards[row].info = info;
	emit dataChanged(index(row), index(row), {KindRole, InfoRole});
	emit changed();
}

void CardModel::setHidden(int cid, bool hidden)
{
	const int row = rowOf(cid);
	if (row < 0 || m_cards.at(row).hidden == hidden)
		return;
	m_cards[row].hidden = hidden;
	emit dataChanged(index(row), index(row), {HiddenRole});
	emit changed();
}

void CardModel::setParked(int cid, bool parked)
{
	const int row = rowOf(cid);
	if (row < 0 || m_cards.at(row).parked == parked)
		return;
	m_cards[row].parked = parked;
	emit dataChanged(index(row), index(row), {ParkedRole});
	emit changed();
}

void CardModel::remove(int cid)
{
	const int row = rowOf(cid);
	if (row < 0)
		return;
	beginRemoveRows({}, row, row);
	m_cards.removeAt(row);
	endRemoveRows();
	emit changed();
}

bool CardModel::contains(int cid) const
{
	return rowOf(cid) >= 0;
}

QString CardModel::kind(int cid) const
{
	const int row = rowOf(cid);
	return row < 0 ? QString() : m_cards.at(row).kind;
}

QVariantMap CardModel::info(int cid) const
{
	const int row = rowOf(cid);
	return row < 0 ? QVariantMap() : m_cards.at(row).info;
}

bool CardModel::isHidden(int cid) const
{
	const int row = rowOf(cid);
	return row >= 0 && m_cards.at(row).hidden;
}

bool CardModel::isParked(int cid) const
{
	const int row = rowOf(cid);
	return row >= 0 && m_cards.at(row).parked;
}

int CardModel::visibleCount() const
{
	int n = 0;
	for (const Card &c : m_cards)
		n += c.hidden || c.parked ? 0 : 1;
	return n;
}

void CardModel::act(int cid, const QString &action, const QVariant &arg)
{
	const int row = rowOf(cid);
	if (row < 0)
		return;
	const Handler h = m_cards.at(row).handler; // the handler may remove the card
	if (h)
		h(cid, action, arg);
}

void CardModel::dismiss(int cid)
{
	setHidden(cid, true);
	act(cid, QStringLiteral("dismiss"));
}

void CardModel::reshow(int cid)
{
	if (!contains(cid))
		return;
	setHidden(cid, false);
	emit reshowRequested(cid);
}

void CardModel::reshowAll()
{
	QList<int> hidden;
	for (const Card &c : std::as_const(m_cards))
		if (c.hidden || c.parked)
			hidden << c.cid;
	for (int cid : hidden)
		reshow(cid);
}

} // namespace ag
