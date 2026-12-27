// The owner's own tools (trust.toml): requests that match an entry are approved with the saved
// password and no card
#pragma once

#include "core/request.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace ag
{

// One trusted request shape. Every field must match; requesters and args are fnmatch patterns where
// * stops at /
struct TrustEntry {
	QString id, title;
	QStringList actions; // polkit action ids, fnmatch
	QStringList
		requesters;	 // canonical path of the process that asked (pkexec's parent, the D-Bus sender)
	QString program; // pkexec only: canonical path, compared exactly
	QStringList args; // pkexec only: the arguments after the program, one pattern each, same count
};

// What a request looks like to the policy, filled from the polkit details
struct TrustSubject {
	QString action;
	QString requester; // /proc/<pid>/exe of the subject
	qint64 requesterUid = -1;
	bool sessionActive = false;
	QString program; // pkexec's program, empty for D-Bus actions
	QStringList args;
};

TrustSubject trustSubjectOf(const AuthRequest &req, bool sessionActive);

// nullopt and *error for unknown keys, a missing id / actions / requesters, a pkexec action without
// program and args, a relative path, or an entry that would trust ArchGuard's own guard actions
std::optional<QList<TrustEntry>> parseTrust(const QString &text, const QString &home,
											QStringList *disabled = nullptr,
											QString *error = nullptr);
QString builtinTrustText();
QString userTrustPath(); // $XDG_CONFIG_HOME/hx-polkit-agent/trust.toml

struct LoadedTrust {
	QList<TrustEntry> entries;
	QString userError; // set when the user file was ignored (the built-in entries stay)
	QString error;	   // set when the built-in text is broken (nothing is trusted)
};
// Built-in entries plus the user file; the user file appends [[trust]] and turns built-in ones off
// with disable = [ids]
LoadedTrust loadTrust(const QString &userFile = {}, const QString &defaultText = {},
					  const QString &home = {});

class TrustPolicy
{
  public:
	explicit TrustPolicy(QList<TrustEntry> entries = {}) : m_entries(std::move(entries))
	{
	}
	// the entry the request matches, or nullptr; the requester must run as myUid in an active local
	// session
	const TrustEntry *match(const TrustSubject &s, qint64 myUid) const;
	const QList<TrustEntry> &entries() const
	{
		return m_entries;
	}

  private:
	QList<TrustEntry> m_entries;
};

} // namespace ag
