#include "ui/card_notices.h"

#include "core/card_model.h"
#include "core/island_feed.h"

#include <notice/notice_host.h>

#include <QSet>

namespace ag {
namespace {
const QString kPassword = QStringLiteral("password");
const QString kHidden = QStringLiteral("hidden");
const QString kKeyboard = QStringLiteral("keyboard");
} // namespace

CardNotices::CardNotices(CardModel *cards, hxui::NoticeHost *host, QObject *parent)
	: QObject(parent), m_cards(cards), m_host(host)
{
	connect(m_cards, &CardModel::changed, this, &CardNotices::sync);
	connect(m_cards, &CardModel::reshowRequested, this, [this](int cid) { m_host->reveal(keyOf(cid)); });
	connect(m_host, &hxui::NoticeHost::stateChanged, this, &CardNotices::onState);
	sync();
}

QString CardNotices::keyOf(int cid)
{
	return IslandFeed::localIdOf(cid);
}

int CardNotices::cidOf(const QString &key)
{
	bool ok = false;
	const int cid = key.startsWith(u'c') ? key.mid(1).toInt(&ok) : 0;
	return ok ? cid : 0;
}

void CardNotices::sync()
{
	if (m_syncing)
		return;
	m_syncing = true;
	QSet<QString> live;
	for (int row = 0; row < m_cards->rowCount(); ++row) {
		const QModelIndex i = m_cards->index(row);
		const int cid = i.data(CardModel::CidRole).toInt();
		const QString kind = i.data(CardModel::KindRole).toString();
		const QString key = keyOf(cid);
		const bool keyboard = kind == kPassword && !(m_islandInput && m_cards->isParked(cid));
		const bool hidden = i.data(CardModel::HiddenRole).toBool();
		live.insert(key);
		if (!m_host->model()->contains(key)) {
			// only cards the island shows are offered to it; info cards always float
			const bool island = !IslandFeed::cardFor(cid, kind, i.data(CardModel::InfoRole).toMap(), 0).isEmpty();
			m_host->post({{QStringLiteral("key"), key},
						  {QStringLiteral("handoff"), island},
						  {kKeyboard, keyboard},
						  {QStringLiteral("timeoutMs"), 0}});
			if (hidden)
				m_host->hide(key);
		} else {
			if (m_host->model()->notice(key).value(kKeyboard).toBool() != keyboard)
				m_host->update(key, {{kKeyboard, keyboard}}); // a password prompt comes to the floating card
			const bool hostHidden = m_host->stateOf(key) == kHidden;
			if (hidden && !hostHidden)
				m_host->hide(key);
			else if (!hidden && hostHidden)
				m_host->reveal(key);
		}
		const QString s = m_host->stateOf(key);
		m_cards->setParked(cid, s == QLatin1String("offered") || s == QLatin1String("deferred"));
	}
	for (const QString &key : m_host->model()->keys())
		if (!live.contains(key))
			m_host->withdraw(key); // answered or ended anywhere: the island drops it on its next read
	m_syncing = false;
}

void CardNotices::setIslandInput(bool on)
{
	if (m_islandInput == on)
		return;
	m_islandInput = on;
	sync();
}

void CardNotices::onState(const QString &key, const QString &state)
{
	const int cid = cidOf(key);
	if (!cid || !m_cards->contains(cid))
		return;
	m_cards->setParked(cid, state == QLatin1String("offered") || state == QLatin1String("deferred"));
	// the island took it over or let it go: a card the user had closed stays closed in CardModel only while the
	// host agrees; showing it again (reveal) clears the close
	if (state == QLatin1String("shown") && m_cards->isHidden(cid))
		m_cards->setHidden(cid, false);
}

} // namespace ag
