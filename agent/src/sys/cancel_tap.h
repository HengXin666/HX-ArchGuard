// Which request polkitd cancelled: polkit-qt's cancelAuthentication() drops the cookie, the D-Bus call carries it
#pragma once

#include <QString>
#include <QStringList>
#include <memory>

namespace ag {

// Watches the shared system bus connection polkit-agent-1 exports the agent object on, and records the cookie
// of each CancelAuthentication call to that object before GLib dispatches it to polkit-qt
class CancelTap {
public:
	CancelTap();
	~CancelTap();
	CancelTap(const CancelTap &) = delete;
	CancelTap &operator=(const CancelTap &) = delete;

	bool install(const QString &objectPath, QString *error);
	// cookies seen since the last call, oldest first
	QStringList take();

	struct State;

private:
	std::shared_ptr<State> m_state;
};

} // namespace ag
