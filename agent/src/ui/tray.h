// Tray icon: pending requests with their actions, the management window, showing closed cards again
#pragma once

#include <QObject>

class QMenu;
class QSystemTrayIcon;

namespace ag {

class AppState;
class CardModel;
class HomeGuard;
class PolkitCards;

class Tray : public QObject {
	Q_OBJECT
public:
	Tray(AppState *app, PolkitCards *polkit, HomeGuard *guard, CardModel *cards, QObject *parent = nullptr);
	~Tray() override;

private:
	void rebuild();

	AppState *m_app;
	PolkitCards *m_polkit;
	HomeGuard *m_guard;
	CardModel *m_cards;
	QSystemTrayIcon *m_icon;
	QMenu *m_menu;
};

} // namespace ag
