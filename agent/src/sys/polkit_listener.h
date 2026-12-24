// polkit-qt6 authentication agent: forwards BeginAuthentication to the Controller, PAM through Session
#pragma once

#include "core/controller.h"
#include "sys/cancel_tap.h"

#include <polkitqt1-agent-listener.h>

namespace ag {

inline const QString kAgentObjectPath = QStringLiteral("/org/hx/ArchGuardAgent");

class PolkitListener : public PolkitQt1::Agent::Listener {
	Q_OBJECT
public:
	explicit PolkitListener(QObject *parent = nullptr);
	void setController(Controller *c)
	{
		m_ctl = c;
	}
	// registers for the given logind session; false and *error when polkit refuses
	bool registerForSession(const QString &sessionId, QString *error);

public Q_SLOTS:
	void initiateAuthentication(const QString &actionId, const QString &message, const QString &iconName,
								const PolkitQt1::Details &details, const QString &cookie,
								const PolkitQt1::Identity::List &identities,
								PolkitQt1::Agent::AsyncResult *result) override;
	bool initiateAuthenticationFinish() override;
	void cancelAuthentication() override;

private:
	Controller *m_ctl = nullptr;
	CancelTap m_cancelTap;
};

// sessions through polkit-agent-helper-1
SessionFactory polkitSessionFactory();

} // namespace ag
