// Bridges the polkit controller to the side cards: one card per request, switching between the request and
// its password prompt
#pragma once

#include "core/card_model.h"
#include "core/controller.h"

#include <QObject>
#include <QVariantList>

namespace ag {

class PolkitCards : public QObject, public RequestSink, public Prompter, public PendingSink {
	Q_OBJECT
	Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
public:
	explicit PolkitCards(CardModel *model, QObject *parent = nullptr);
	void setController(Controller *c)
	{
		m_ctl = c;
	}

	int show(const RequestView &view) override;
	void close(int handle) override;
	void info(const QString &title, const QString &body) override;
	void ask(const QString &pid, const PromptView &view, PromptCallback cb) override;
	void close(const QString &pid) override;
	void update(const QList<PendingView> &items) override;

	QVariantList pending() const
	{
		return m_pending;
	}
	// tray and window: show the card again (closing a card never denies)
	Q_INVOKABLE void reshow(const QString &pid);
	Q_INVOKABLE void act(const QString &pid, const QString &key);
	int cardOf(const QString &pid) const;

signals:
	void pendingChanged();

private:
	struct Entry {
		int cid = 0;
		bool hasRequest = false;
		RequestView req;
		std::optional<PromptView> prompt;
		PromptCallback cb;
		bool busy = false;
	};
	void onCard(int cid, const QString &action, const QVariant &arg);
	void refresh(const QString &pid);
	QString pidOf(int cid) const;

	CardModel *m_model;
	Controller *m_ctl = nullptr;
	QMap<QString, Entry> m_entries;
	QVariantList m_pending;
};

QVariantMap requestInfo(const RequestView &v);
QVariantMap promptInfo(const PromptView &v);

} // namespace ag
