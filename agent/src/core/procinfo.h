// polkit only passes polkit.subject-pid / polkit.caller-pid; fill in pkexec's command and the calling program
// from /proc. The values are for display, risk and approval keys, never logged verbatim.
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

namespace ag {

using Details = QMap<QString, QString>;

QStringList readArgv(const QString &pid, const QString &proc = QStringLiteral("/proc"));
QString readExe(const QString &pid, const QString &proc = QStringLiteral("/proc"));
// [pkexec, --user, root, /usr/bin/foo, a, b] -> program / command_line / user; empty when not pkexec
Details parsePkexec(const QStringList &argv);
// Uid (real) and PPid from /proc/<pid>/status, -1 when unreadable
qint64 readStatusField(const QString &pid, const QString &field,
					   const QString &proc = QStringLiteral("/proc"));
// a copy with requester / requester-uid (the process that asked: the subject, or pkexec's parent
// when the subject is pkexec itself) and program / command_line / user (pkexec) or caller filled
// in; program kept when set
Details enrichDetails(const Details &details, const QString &proc = QStringLiteral("/proc"));
// whether the subject and caller processes of a request still exist
bool requestProcessesAlive(const Details &details, const QString &proc = QStringLiteral("/proc"));

} // namespace ag
