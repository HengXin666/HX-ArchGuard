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
// a copy with program / command_line / user (pkexec) or caller filled in; unchanged when program is set
Details enrichDetails(const Details &details, const QString &proc = QStringLiteral("/proc"));
// whether the subject and caller processes of a request still exist
bool requestProcessesAlive(const Details &details, const QString &proc = QStringLiteral("/proc"));

} // namespace ag
