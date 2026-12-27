#include "core/procinfo.h"

#include "core/shlex.h"

#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace ag {
namespace {

bool isPid(const QString &s)
{
	bool ok = false;
	return !s.isEmpty() && s.toUInt(&ok) > 0 && ok;
}

} // namespace

QStringList readArgv(const QString &pid, const QString &proc)
{
	QFile f(proc + u'/' + pid + QStringLiteral("/cmdline"));
	if (!f.open(QIODevice::ReadOnly))
		return {};
	QStringList out;
	for (const QByteArray &a : f.readAll().split('\0'))
		if (!a.isEmpty())
			out << QString::fromUtf8(a);
	return out;
}

QString readExe(const QString &pid, const QString &proc)
{
	const QString link = QFile::symLinkTarget(proc + u'/' + pid + QStringLiteral("/exe"));
	if (!link.isEmpty())
		return link;
	const QStringList argv = readArgv(pid, proc);
	return argv.isEmpty() ? QString() : argv.first();
}

Details parsePkexec(const QStringList &argv)
{
	if (argv.isEmpty() || QFileInfo(argv.first()).fileName() != QLatin1String("pkexec"))
		return {};
	int i = 1;
	QString user;
	while (i < argv.size()) {
		const QString &a = argv.at(i);
		if (a == QLatin1String("--user") && i + 1 < argv.size()) {
			user = argv.at(i + 1);
			i += 2;
		} else if (a.startsWith(QStringLiteral("--user="))) {
			user = a.section(u'=', 1);
			++i;
		} else if (a == QLatin1String("--keep-cwd") || a == QLatin1String("--disable-internal-agent")) {
			++i;
		} else if (a == QLatin1String("--")) {
			++i;
			break;
		} else {
			break;
		}
	}
	if (i >= argv.size())
		return {};
	QStringList rest = argv.mid(i);
	QString prog = rest.first();
	if (!prog.startsWith(u'/')) {
		const QString found = QStandardPaths::findExecutable(prog);
		if (!found.isEmpty())
			prog = found;
	}
	rest[0] = prog;
	return {{QStringLiteral("program"), prog},
			{QStringLiteral("command_line"), shlexJoin(rest)},
			{QStringLiteral("user"), user.isEmpty() ? QStringLiteral("root") : user}};
}

qint64 readStatusField(const QString &pid, const QString &field, const QString &proc)
{
	QFile f(proc + u'/' + pid + QStringLiteral("/status"));
	if (!f.open(QIODevice::ReadOnly))
		return -1;
	const QByteArray key = field.toLatin1() + ':';
	for (const QByteArray &line : f.readAll().split('\n')) {
		if (!line.startsWith(key))
			continue;
		const QList<QByteArray> parts = line.mid(key.size()).simplified().split(' ');
		bool ok = false;
		const qint64 v = parts.value(0).toLongLong(&ok);
		return ok ? v : -1;
	}
	return -1;
}

// pkexec uses its parent as the subject; when the subject is pkexec itself the asking process is
// one up
static void addRequester(Details &out, const QString &subject, const QString &proc)
{
	if (!isPid(subject))
		return;
	QString pid = subject;
	if (!parsePkexec(readArgv(pid, proc)).isEmpty()) {
		const qint64 ppid = readStatusField(pid, QStringLiteral("PPid"), proc);
		if (ppid <= 0)
			return;
		pid = QString::number(ppid);
	}
	const QString exe = QFile::symLinkTarget(proc + u'/' + pid + QStringLiteral("/exe"));
	const qint64 uid = readStatusField(pid, QStringLiteral("Uid"), proc);
	if (exe.isEmpty() || uid < 0)
		return;
	out.insert(QStringLiteral("requester"), exe);
	out.insert(QStringLiteral("requester-uid"), QString::number(uid));
}

Details enrichDetails(const Details &details, const QString &proc)
{
	Details out = details;
	const QString subject = out.value(QStringLiteral("polkit.subject-pid"));
	const QString caller = out.value(QStringLiteral("polkit.caller-pid"));
	addRequester(out, subject, proc);
	if (!out.value(QStringLiteral("program")).isEmpty())
		return out;
	for (const QString &pid : {subject, caller}) {
		if (!isPid(pid))
			continue;
		const Details pk = parsePkexec(readArgv(pid, proc));
		if (!pk.isEmpty()) {
			out.insert(pk);
			return out;
		}
	}
	const QString pid = isPid(caller) ? caller : subject;
	if (isPid(pid)) {
		const QString exe = readExe(pid, proc);
		if (!exe.isEmpty())
			out.insert(QStringLiteral("caller"), exe);
	}
	return out;
}

bool requestProcessesAlive(const Details &details, const QString &proc)
{
	for (const char *key : {"polkit.subject-pid", "polkit.caller-pid"}) {
		const QString pid = details.value(QString::fromLatin1(key));
		if (isPid(pid) && !QFileInfo::exists(proc + u'/' + pid))
			return false;
	}
	return true;
}

} // namespace ag
