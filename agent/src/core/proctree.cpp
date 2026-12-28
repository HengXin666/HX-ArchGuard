#include "core/proctree.h"

#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace ag {
namespace {

QByteArray readSmall(const QString &path, qint64 max = 64 * 1024)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly))
		return {};
	return f.read(max);
}

// the session and the desktop around it: the chain stops below them
bool isSessionRoot(const QString &comm)
{
	static const QSet<QString> roots{
		QStringLiteral("systemd"),		   QStringLiteral("init"),
		QStringLiteral("plasmashell"),	   QStringLiteral("kwin_wayland"),
		QStringLiteral("kwin_x11"),		   QStringLiteral("ksmserver"),
		QStringLiteral("plasma_session"),  QStringLiteral("startplasma-way"),
		QStringLiteral("startplasma-x11"), QStringLiteral("krunner"),
		QStringLiteral("kded6"),		   QStringLiteral("gnome-shell"),
		QStringLiteral("gnome-session-b"), QStringLiteral("sddm"),
		QStringLiteral("sddm-helper"),	   QStringLiteral("gdm-session-wor"),
		QStringLiteral("login"),		   QStringLiteral("xdg-desktop-por"),
	};
	return roots.contains(comm);
}

qint64 statusField(const QByteArray &status, const char *key)
{
	const QByteArray k = QByteArray(key) + ':';
	for (const QByteArray &line : status.split('\n')) {
		if (!line.startsWith(k))
			continue;
		bool ok = false;
		const qint64 v = line.mid(k.size()).simplified().split(' ').value(0).toLongLong(&ok);
		return ok ? v : -1;
	}
	return -1;
}

// strip "app-", the launcher and the random tail; ids escape '-' as \x2d
QString unescapeUnit(QString s)
{
	return s.replace(QStringLiteral("\\x2d"), QStringLiteral("-"));
}

} // namespace

QString ProcNode::name() const
{
	if (!comm.isEmpty())
		return comm;
	QString e = exe;
	if (e.endsWith(QLatin1String(" (deleted)")))
		e.chop(10);
	return QFileInfo(e).fileName();
}

ProcNode readProcNode(qint64 pid, const QString &proc)
{
	ProcNode n;
	if (pid <= 0)
		return n;
	const QString dir = proc + u'/' + QString::number(pid);
	const QByteArray status = readSmall(dir + QStringLiteral("/status"));
	if (status.isEmpty())
		return n;
	n.pid = pid;
	n.ppid = statusField(status, "PPid");
	n.uid = statusField(status, "Uid");
	n.comm = QString::fromUtf8(readSmall(dir + QStringLiteral("/comm"), 64)).trimmed();
	n.exe = QFile::symLinkTarget(dir + QStringLiteral("/exe"));
	n.cwd = QFile::symLinkTarget(dir + QStringLiteral("/cwd"));
	for (const QByteArray &a : readSmall(dir + QStringLiteral("/cmdline"), 16 * 1024).split('\0'))
		if (!a.isEmpty())
			n.argv << QString::fromUtf8(a);
	for (const QByteArray &line : readSmall(dir + QStringLiteral("/cgroup"), 4096).split('\n')) {
		if (!line.startsWith("0::"))
			continue;
		const QString path = QString::fromUtf8(line.mid(3)).trimmed();
		n.cgroupLeaf = path.section(u'/', -1);
		n.inUserManager = path.contains(QStringLiteral("/user@"));
	}
	for (const QByteArray &kv : readSmall(dir + QStringLiteral("/environ"), 256 * 1024).split('\0'))
		if (kv.startsWith("APPIMAGE="))
			n.appImage = QString::fromUtf8(kv.mid(9));
	return n;
}

QList<ProcNode> processChain(qint64 leaf, const QString &proc, int maxDepth)
{
	QList<ProcNode> out;
	QSet<qint64> seen;
	qint64 pid = leaf;
	qint64 uid = -1;
	while (pid > 1 && out.size() < maxDepth && !seen.contains(pid)) {
		seen.insert(pid);
		ProcNode n = readProcNode(pid, proc);
		if (!n.pid || isSessionRoot(n.comm))
			break;
		if (uid < 0)
			uid = n.uid;
		else if (n.uid != uid)
			break;
		pid = n.ppid;
		out << n;
	}
	return out;
}

QString cgroupAppId(const QString &leaf)
{
	QString s = leaf;
	if (!s.startsWith(QLatin1String("app-")))
		return {};
	s = s.mid(4);
	if (s.endsWith(QLatin1String(".service"))) {
		s.chop(8);
		const int at = s.indexOf(u'@');
		if (at >= 0)
			s.truncate(at);
	} else if (s.endsWith(QLatin1String(".scope"))) {
		s.chop(6);
		const int dash = s.lastIndexOf(u'-');
		if (dash <= 0)
			return {};
		s.truncate(dash);
	} else {
		return {};
	}
	// app-<launcher>-<id>: ids have no bare '-', the launcher is the part before the last one
	return unescapeUnit(s.section(u'-', -1));
}

QString cgroupFlatpakId(const QString &leaf)
{
	if (!leaf.startsWith(QLatin1String("app-flatpak-")))
		return {};
	return cgroupAppId(leaf);
}

QString cgroupSnapName(const QString &leaf)
{
	if (!leaf.startsWith(QLatin1String("snap.")) || !leaf.endsWith(QLatin1String(".scope")))
		return {};
	return leaf.section(u'.', 1, 1);
}

QString cgroupUnit(const QString &leaf)
{
	if (!leaf.endsWith(QLatin1String(".service")) || leaf.startsWith(QLatin1String("app-")) ||
		leaf.startsWith(QLatin1String("user@")))
		return {};
	return unescapeUnit(leaf);
}

} // namespace ag
