// Who asked: the first meaningful owner above the requesting process (a desktop app, a terminal's
// shell, an AI agent, a systemd --user unit, an SSH session), its process, and the chain below it.
// Display only. Names come from files and processes the requesting user controls, so nothing may
// decide a request by them; the card marks the ones that are trivially faked (AppImage mounts,
// /tmp, deleted executables).
#pragma once

#include "core/appindex.h"
#include "core/proctree.h"

#include <QVariantMap>

namespace ag {

// control characters, bidi overrides and zero-width characters escaped as \xNN / <U+XXXX>,
// whitespace runs collapsed, the middle elided past max characters
QString displayText(const QString &s, int max);

struct ChainLink {
	QString label;		 // the app name, the agent, or the process name
	qint64 pid = 0;		 // 0 for the program pkexec is about to run
	QString cmd, cwd;
};

struct Requester {
	enum class Trust { System, User, Unverified };
	QString kind;	 // app | terminal | agent | unit | ssh, empty when no owner was found
	QString name;	 // 「终端 Konsole」, 「微信」, 「Claude Code」, a unit's Description
	QString icon;	 // an icon file, empty when none
	QString process; // the owner's process name (the leaf's when there is no owner)
	qint64 pid = 0;
	QString id;		 // desktop id, flatpak / snap id, AppImage file, unit name
	Trust trust = Trust::User;
	QString trustNote; // why the name is not verified
	QList<ChainLink> chain; // the topmost process first, the requesting one last

	// sanitized for the cards and the island; empty slots are left out
	QVariantMap toMap() const;
};

class RequesterResolver {
public:
	explicit RequesterResolver(AppIndex *apps, QString proc = QStringLiteral("/proc"));

	// leaf: the requesting pid. target: pkexec's program and command line, shown as the last link.
	// exe: what the caller already knows the leaf ran (home guard); a live pid with another exe is
	// a reused pid and is not walked
	// comm: the process name the caller saw, used when the pid is already gone
	Requester describe(qint64 leaf, const QString &target = {}, const QString &targetCmd = {},
					   const QString &exe = {}, const QString &comm = {});

	// directories anyone can write to: a program there gets 未验证 (tests point it elsewhere)
	void setVolatileDirs(QStringList dirs)
	{
		m_volatileDirs = std::move(dirs);
	}

private:
	QString volatileReason(const QString &exe) const;
	struct Hit {
		QString kind, name, icon, id, note;
		Requester::Trust trust = Requester::Trust::User;
	};
	Hit appOf(const ProcNode &n);
	Hit classify(const ProcNode &n, const ProcNode *parent);

	AppIndex *m_apps;
	QString m_proc;
	QStringList m_volatileDirs{QStringLiteral("/tmp/"), QStringLiteral("/var/tmp/"), QStringLiteral("/dev/shm/"),
							   QStringLiteral("/run/user/")};
};

// describe() with the session's XDG dirs and /proc, as a card map
QVariantMap describeRequester(qint64 pid, const QString &target = {}, const QString &targetCmd = {},
							  const QString &exe = {}, const QString &comm = {});

} // namespace ag
