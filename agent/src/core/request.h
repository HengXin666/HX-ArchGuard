// One BeginAuthentication call, independent of polkit-qt
#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <optional>

namespace ag {

struct Identity {
	QString kind; // user | group | netgroup
	qint64 uid = -1;
	QString name;

	QString label() const;
};

struct MatchKey {
	QString action, program, digest;
	bool operator==(const MatchKey &) const = default;
};

struct AuthRequest {
	QString actionId, message, iconName, cookie;
	QMap<QString, QString> details;
	QList<Identity> identities;
	QVariantMap who; // core/requester: display only, never part of a decision

	QString program() const
	{
		return details.value(QStringLiteral("program"));
	}
	QString commandLine() const
	{
		return details.value(QStringLiteral("command_line"));
	}
	QString targetUser() const
	{
		return details.value(QStringLiteral("user"));
	}
	QString caller() const
	{
		return details.value(QStringLiteral("caller"));
	}
	// command_line split like a shell; whitespace split when that fails
	QStringList argv() const;
	// remembered approvals match on (action, program, cmdline hash); non-pkexec actions on (action, caller)
	MatchKey matchKey() const;
	QString shortId() const;
	// safe for logs: action id, program basename and a cmdline hash, never the cmdline itself
	QString logRepr() const;
};

QString cmdlineHash(const QString &cmdline, const QString &targetUser = {});
// the current user first, else the first unix user (e.g. root)
std::optional<Identity> pickIdentity(const QList<Identity> &ids, qint64 myUid);

} // namespace ag
