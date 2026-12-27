// The side cards through HX-UI-Qt's NoticeHost: one notice per card (key c<cid>, the island's local
// id), so the host picks the screen and corner, stacks the window and hands cards to HX-Island
// first (sys/island_handoff). CardModel stays the only source of the cards and of their answers
// (CardModel::act); this only mirrors:
//   card added / removed      -> post / withdraw
//   card closed / reshown     -> host hide / reveal (reshowRequested: tray, island "open",
//   renotify) kind becomes password     -> keyboard notice on the floating card, unless an input
//   island holds it host offered / deferred   -> CardModel parked (the floating stack leaves it
//   out)
#pragma once

#include <QObject>

namespace hxui {
class NoticeHost;
}

namespace ag {

class CardModel;

class CardNotices : public QObject {
	Q_OBJECT
public:
	CardNotices(CardModel *cards, hxui::NoticeHost *host, QObject *parent = nullptr);

	// the island answers requests itself: a password prompt on a card the island holds stays there
	void setIslandInput(bool on);

	static QString keyOf(int cid);
	static int cidOf(const QString &key);

private:
	void sync();
	void onState(const QString &key, const QString &state);

	CardModel *m_cards;
	hxui::NoticeHost *m_host;
	bool m_syncing = false;
	bool m_islandInput = false;
};

} // namespace ag
