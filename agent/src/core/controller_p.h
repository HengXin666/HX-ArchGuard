// Controller internals shared by controller.cpp and controller_session.cpp
#pragma once

#include "core/controller.h"

namespace ag {

struct Controller::Pending {
	AuthRequest req;
	Risk risk;
	std::optional<Identity> ident;
	DoneCallback done;
	int card = 0;  // RequestSink handle, 0 = not shown
	int timer = 0; // Scheduler id
	std::unique_ptr<AuthSession> session;
	bool remember = false;
	QString source; // stored | card
	std::optional<QString> password; // cleared when the request ends
	bool answered = false;
	bool storePassword = false;
	int attempts = 0;
	bool silent = false;
	QString trustedTitle, trustedWhat; // set when trust.toml approved it
	bool finished = false;

	QString id() const
	{
		return req.shortId();
	}
};

QString cardTitle(bool high);
QString plain(const QString &text);

} // namespace ag
