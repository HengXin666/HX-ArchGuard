// Home-guard client logic: denied events become cards in enforce mode, everything goes to the event list
#pragma once

#include "core/card_model.h"
#include "core/guard_backend.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <functional>

namespace ag {

class HomeGuard : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool available READ available NOTIFY stateChanged)
	Q_PROPERTY(QString mode READ mode NOTIFY stateChanged)
	Q_PROPERTY(QString target READ target NOTIFY stateChanged)
	Q_PROPERTY(QVariantList rules READ rules NOTIFY rulesChanged)
	Q_PROPERTY(QVariantList events READ events NOTIFY eventsChanged)
	Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
	Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
public:
	static constexpr int kMaxEvents = 500;
	static constexpr int kOnceMs = 120 * 1000;	 // an allow-once rule lives until the retry or this long
	static constexpr int kCardMs = 10 * 60 * 1000; // unanswered cards leave the stack, the event stays listed

	HomeGuard(GuardBackend *backend, CardModel *cards, QObject *parent = nullptr);

	bool available() const
	{
		return m_backend->available();
	}
	QString mode() const
	{
		return m_mode;
	}
	QString target() const
	{
		return m_target;
	}
	QVariantList rules() const;
	QVariantList events() const;
	QVariantList pending() const;
	QString lastError() const
	{
		return m_error;
	}
	const QList<GuardRule> &ruleList() const
	{
		return m_rules;
	}

	Q_INVOKABLE void refresh();
	Q_INVOKABLE void setMode(const QString &mode);
	Q_INVOKABLE void removeRule(const QString &id);
	Q_INVOKABLE void addRule(const QString &exe, const QString &pattern, const QString &decision);
	// card actions: once | always | deny | never; pattern = the name or the offered prefix
	Q_INVOKABLE void decide(int cid, const QString &action, const QString &pattern = {});
	Q_INVOKABLE void reshow(int cid);

	void handleEvent(const HomeEvent &e);
	// who wrote: core/requester on the event's pid by default, read when the card is made
	using Describe = std::function<QVariantMap(const HomeEvent &e)>;
	void setDescribe(Describe d)
	{
		m_describe = std::move(d);
	}
	int onceGrants() const
	{
		return int(m_once.size());
	}

signals:
	void stateChanged();
	void rulesChanged();
	void eventsChanged();
	void pendingChanged();
	void errorChanged();
	void cardShown(int cid);

private:
	struct Card {
		HomeEvent event;
		int count = 1;
		QString key;
	};
	struct Once {
		QString id, exe, name, restore; // restore: decision of an exact rule that existed before
	};
	void onAvailable(bool up);
	void setError(const QString &e);
	void showCard(const HomeEvent &e);
	void dropCard(int cid);
	void grantOnce(const HomeEvent &e);
	void endOnce(const QString &key);
	void reloadRules();

	GuardBackend *m_backend;
	CardModel *m_cards;
	QString m_mode, m_target, m_error;
	QList<GuardRule> m_rules;
	QList<HomeEvent> m_events; // newest last
	QHash<int, Card> m_open;	 // card id -> card
	QHash<QString, Once> m_once; // exe \n name -> grant
	Describe m_describe;
};

QString guardKey(const QString &exe, const QString &name);

} // namespace ag
