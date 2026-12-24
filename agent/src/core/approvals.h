// Remembered approvals in ~/.config/hx-polkit-agent/approvals.json (same file and format as the Python agent).
// Stores only action id, program path, the cmdline sha256 and times; never the command line.
#pragma once

#include "core/request.h"

#include <QList>
#include <QString>
#include <functional>
#include <optional>

namespace ag {

struct Approval {
	QString id, action, program, cmdlineSha256;
	double created = 0, lastUsed = 0;
	int uses = 0;

	MatchKey key() const
	{
		return {action, program, cmdlineSha256};
	}
};

class ApprovalStore {
public:
	using Clock = std::function<double()>;
	explicit ApprovalStore(QString path, Clock clock = {});

	// A corrupt file reads as empty and is left untouched until the next change
	void reload();
	bool save();
	QList<Approval> list() const
	{
		return m_items;
	}
	std::optional<Approval> find(const AuthRequest &req) const;
	Approval add(const AuthRequest &req);
	void touch(const QString &id);
	bool revoke(const QString &id);
	int clear();
	const QString &path() const
	{
		return m_path;
	}

private:
	QString m_path;
	Clock m_clock;
	QList<Approval> m_items;
};

QString defaultConfigDir(); // $XDG_CONFIG_HOME/hx-polkit-agent

} // namespace ag
