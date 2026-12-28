// The process that asked and its ancestors, read from /proc at the moment a request arrives.
// Display only: nothing here decides a request (trust.toml and the approval keys read procinfo).
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace ag {

struct ProcNode {
	qint64 pid = 0, ppid = 0, uid = -1;
	QString comm;		// /proc/<pid>/comm, what ps shows
	QString exe;		// /proc/<pid>/exe, may end in " (deleted)"
	QString cwd;		// empty when unreadable
	QStringList argv;
	QString cgroupLeaf; // last component of the unified cgroup path, e.g. app-org.kde.konsole-1234.scope
	bool inUserManager = false; // the cgroup sits under user@<uid>.service
	QString appImage;	// $APPIMAGE of the process (spoofable, like everything in its environment)

	QString name() const; // comm, else the exe basename
};

// One process; pid 0 when /proc/<pid> is gone or unreadable
ProcNode readProcNode(qint64 pid, const QString &proc = QStringLiteral("/proc"));

// The leaf first, then each parent, up to and excluding the session itself (systemd --user, the
// desktop shell, the login manager, pid 1) or a process of another user. At most maxDepth nodes.
QList<ProcNode> processChain(qint64 leaf, const QString &proc = QStringLiteral("/proc"), int maxDepth = 24);

// app-[<launcher>-]<id>(-<random>.scope|@<random>.service) -> id with \x2d unescaped; empty otherwise
QString cgroupAppId(const QString &leaf);
// app-flatpak-<id>-<n>.scope -> <id>
QString cgroupFlatpakId(const QString &leaf);
// snap.<name>.<app>-<uuid>.scope -> <name>
QString cgroupSnapName(const QString &leaf);
// <unit>.service when it is not an app-*.service (a plain systemd --user unit)
QString cgroupUnit(const QString &leaf);

} // namespace ag
