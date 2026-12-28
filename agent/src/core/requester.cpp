#include "core/requester.h"

#include "core/shlex.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QUrl>

namespace ag {
namespace {

const QString kSep = QStringLiteral(" › ");

bool invisible(char32_t c)
{
	return (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || (c >= 0x200B && c <= 0x200F) ||
		   c == 0x061C || c == 0x2060 || c == 0xFEFF;
}

QString stripDeleted(QString exe)
{
	if (exe.endsWith(QLatin1String(" (deleted)")))
		exe.chop(10);
	return exe;
}


bool systemExe(const QString &exe)
{
	const QFileInfo fi(exe);
	return fi.exists() && fi.ownerId() == 0 && QFileInfo(fi.absolutePath()).ownerId() == 0;
}

// CLI agents by process name; node / python run several of them as scripts
const QHash<QString, QString> &agents()
{
	static const QHash<QString, QString> m{
		{QStringLiteral("claude"), QStringLiteral("Claude Code")},
		{QStringLiteral("codex"), QStringLiteral("Codex CLI")},
		{QStringLiteral("gemini"), QStringLiteral("Gemini CLI")},
		{QStringLiteral("aider"), QStringLiteral("Aider")},
		{QStringLiteral("opencode"), QStringLiteral("OpenCode")},
		{QStringLiteral("cursor-agent"), QStringLiteral("Cursor Agent")},
		{QStringLiteral("goose"), QStringLiteral("Goose")},
		{QStringLiteral("qwen"), QStringLiteral("Qwen Code")},
		{QStringLiteral("hxoa"), QStringLiteral("hxoa")},
		{QStringLiteral("hxoad"), QStringLiteral("hxoad")},
	};
	return m;
}

bool isShell(const QString &comm)
{
	static const QSet<QString> s{QStringLiteral("bash"), QStringLiteral("zsh"),	 QStringLiteral("fish"),
								 QStringLiteral("sh"),	 QStringLiteral("dash"), QStringLiteral("nu"),
								 QStringLiteral("ksh"),	 QStringLiteral("tcsh"), QStringLiteral("xonsh")};
	return s.contains(comm);
}

bool knownTerminal(const QString &base)
{
	static const QSet<QString> s{
		QStringLiteral("konsole"),	 QStringLiteral("yakuake"),		QStringLiteral("gnome-terminal-server"),
		QStringLiteral("kitty"),	 QStringLiteral("alacritty"),	QStringLiteral("wezterm-gui"),
		QStringLiteral("foot"),		 QStringLiteral("ghostty"),		QStringLiteral("xterm"),
		QStringLiteral("tilix"),	 QStringLiteral("terminator"),	QStringLiteral("xfce4-terminal"),
		QStringLiteral("qterminal"), QStringLiteral("deepin-terminal"), QStringLiteral("ptyxis")};
	return s.contains(base);
}

QString agentOf(const ProcNode &n)
{
	const QString base = QFileInfo(stripDeleted(n.exe)).fileName();
	for (const QString &k : {n.comm, base})
		if (agents().contains(k))
			return agents().value(k);
	static const QSet<QString> interp{QStringLiteral("node"), QStringLiteral("bun"), QStringLiteral("deno"),
									  QStringLiteral("python3"), QStringLiteral("python")};
	if (interp.contains(n.comm) || interp.contains(base))
		for (const QString &a : n.argv.mid(1, 2)) {
			const QString script = QFileInfo(a).fileName().section(u'.', 0, 0);
			if (agents().contains(script))
				return agents().value(script);
		}
	return {};
}

// Name[<locale>] / Name of the .desktop file at the top of a mounted AppImage
QString appImageName(const QString &mountRoot, const QString &locale)
{
	const QString lang = locale.section(u'_', 0, 0);
	for (const QFileInfo &fi : QDir(mountRoot).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files)) {
		QFile f(fi.filePath());
		if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024)
			continue;
		QString name, full, part;
		for (const QByteArray &raw : f.readAll().split('\n')) {
			const QString line = QString::fromUtf8(raw).trimmed();
			const QString key = line.section(u'=', 0, 0), value = line.section(u'=', 1).trimmed();
			if (key == QLatin1String("Name") && name.isEmpty())
				name = value;
			else if (!locale.isEmpty() && key == QStringLiteral("Name[%1]").arg(locale))
				full = value;
			else if (!lang.isEmpty() && key == QStringLiteral("Name[%1]").arg(lang))
				part = value;
		}
		return !full.isEmpty() ? full : !part.isEmpty() ? part : name;
	}
	return {};
}

} // namespace

// writable by anyone or made up on the spot: a name found through it proves nothing
QString RequesterResolver::volatileReason(const QString &exe) const
{
	if (exe.endsWith(QLatin1String(" (deleted)")))
		return QStringLiteral("程序文件已被删除或替换");
	if (exe.startsWith(QLatin1String("/tmp/.mount_")))
		return QStringLiteral("从 /tmp 挂载的 AppImage, 名字由它自己声明");
	if (exe.startsWith(QLatin1String("/memfd:")))
		return QStringLiteral("程序只在内存里");
	for (const QString &d : m_volatileDirs)
		if (exe.startsWith(d))
			return QStringLiteral("程序在临时目录里");
	return {};
}

QString displayText(const QString &s, int max)
{
	QList<char32_t> out;
	bool space = false;
	auto push = [&](const QString &t) {
		for (char32_t c : t.toUcs4())
			out << c;
	};
	for (char32_t c : s.toUcs4()) {
		if (c == u' ' || c == u'\t' || c == 0x3000) {
			space = !out.isEmpty();
			continue;
		}
		if (space) {
			out << U' ';
			space = false;
		}
		if (c < 0x20 || (c >= 0x7f && c <= 0x9f))
			push(QStringLiteral("\\x%1").arg(uint(c), 2, 16, QLatin1Char('0')));
		else if (invisible(c))
			push(QStringLiteral("<U+%1>").arg(QString::number(uint(c), 16).toUpper()));
		else
			out << c;
	}
	if (max > 1 && out.size() > max) {
		const int head = (max - 1) / 2, tail = max - 1 - head;
		out = out.mid(0, head) + QList<char32_t>{U'…'} + out.mid(out.size() - tail);
	}
	return QString::fromUcs4(out.constData(), out.size());
}

QVariantMap Requester::toMap() const
{
	QVariantMap m;
	auto put = [&m](const char *key, const QString &v, int max) {
		const QString t = displayText(v, max);
		if (!t.isEmpty())
			m.insert(QString::fromLatin1(key), t);
	};
	put("kind", kind, 16);
	put("name", name, 40);
	put("process", process, 32);
	put("id", id, 64);
	if (!icon.isEmpty())
		m.insert(QStringLiteral("icon"), QUrl::fromLocalFile(icon).toString());
	if (pid > 0)
		m.insert(QStringLiteral("pid"), pid);
	if (trust == Trust::Unverified) {
		m.insert(QStringLiteral("unverified"), true);
		put("trustNote", trustNote, 60);
	}
	QStringList labels;
	QVariantList nodes;
	for (const ChainLink &l : chain) {
		labels << displayText(l.label, 20);
		QVariantMap n{{QStringLiteral("label"), displayText(l.label, 40)}};
		if (l.pid > 0)
			n.insert(QStringLiteral("pid"), l.pid);
		if (!l.cmd.isEmpty())
			n.insert(QStringLiteral("cmd"), displayText(l.cmd, 240));
		if (!l.cwd.isEmpty())
			n.insert(QStringLiteral("cwd"), displayText(l.cwd, 120));
		nodes << n;
	}
	if (labels.size() > 1) {
		if (labels.size() > 5)
			labels = labels.mid(0, 2) + QStringList{QStringLiteral("…")} + labels.mid(labels.size() - 2);
		m.insert(QStringLiteral("chain"), labels.join(kSep));
		m.insert(QStringLiteral("nodes"), nodes);
	}
	return m;
}

RequesterResolver::RequesterResolver(AppIndex *apps, QString proc) : m_apps(apps), m_proc(std::move(proc))
{
}

RequesterResolver::Hit RequesterResolver::appOf(const ProcNode &n)
{
	using T = Requester::Trust;
	Hit h;
	const QString exe = stripDeleted(n.exe);
	const QString why = volatileReason(n.exe);
	auto take = [&](const DesktopApp *a, T trust, const QString &note) {
		h.kind = QStringLiteral("app");
		h.name = a->name;
		h.icon = m_apps->iconFile(a->icon);
		h.id = a->flatpak.isEmpty() ? a->id : a->flatpak;
		h.trust = trust;
		h.note = note;
	};
	// AppImage: the mount and $APPIMAGE are whatever the program says they are
	const bool mounted = exe.startsWith(QLatin1String("/tmp/.mount_"));
	if (mounted || !n.appImage.isEmpty()) {
		const QString note = QStringLiteral("AppImage, 名字由它自己声明");
		const QString image = QFileInfo(n.appImage).canonicalFilePath();
		if (const DesktopApp *a = image.isEmpty() ? nullptr : m_apps->byExe(image)) {
			take(a, T::Unverified, note);
		} else if (mounted) {
			const QString root = exe.section(u'/', 0, 2);
			h.kind = QStringLiteral("app");
			h.name = appImageName(root, m_apps->locale());
			h.trust = T::Unverified;
			h.note = note;
		}
		if (!h.kind.isEmpty() && !n.appImage.isEmpty())
			h.id = QFileInfo(n.appImage).fileName();
		if (!h.kind.isEmpty() && !h.name.isEmpty())
			return h;
		h = {};
	}
	const QString canon = QFileInfo(exe).canonicalFilePath();
	if (const DesktopApp *a = canon.isEmpty() ? nullptr : m_apps->byExe(canon)) {
		const T trust = !why.isEmpty() ? T::Unverified
						: (systemExe(canon) && a->systemFile) ? T::System
															  : T::User;
		take(a, trust, why);
		return h;
	}
	const QString flatpak = cgroupFlatpakId(n.cgroupLeaf);
	if (const DesktopApp *a = flatpak.isEmpty() ? nullptr : m_apps->byId(flatpak)) {
		QFile info(m_proc + u'/' + QString::number(n.pid) + QStringLiteral("/root/.flatpak-info"));
		const bool real = info.open(QIODevice::ReadOnly) &&
						  info.read(8192).contains(QByteArray("name=") + flatpak.toUtf8() + '\n');
		take(a, real ? T::User : T::Unverified, real ? QString() : QStringLiteral("只按 cgroup 名推断"));
		h.id = flatpak;
		return h;
	}
	const QString snap = cgroupSnapName(n.cgroupLeaf);
	if (const DesktopApp *a = snap.isEmpty() ? nullptr : m_apps->byId(snap + u'_' + snap)) {
		take(a, systemExe(canon) ? T::System : T::Unverified, QStringLiteral("只按 cgroup 名推断"));
		h.id = snap;
		return h;
	}
	if (systemExe(canon))
		if (const DesktopApp *a = m_apps->byBasename(QFileInfo(canon).fileName())) {
			take(a, T::User, {});
			return h;
		}
	return {};
}

RequesterResolver::Hit RequesterResolver::classify(const ProcNode &n, const ProcNode *parent)
{
	using T = Requester::Trust;
	const QString why = volatileReason(n.exe);
	if (const QString agent = agentOf(n); !agent.isEmpty()) {
		Hit h{QStringLiteral("agent"), agent, {}, {}, why, why.isEmpty() ? T::User : T::Unverified};
		if (n.inUserManager)
			h.id = cgroupUnit(n.cgroupLeaf);
		return h;
	}
	if (n.comm.startsWith(QLatin1String("sshd")))
		return {QStringLiteral("ssh"), QStringLiteral("SSH 远程会话"), {}, {}, {}, T::System};
	if (isShell(n.comm) && parent) {
		Hit term = appOf(*parent);
		const DesktopApp *a = term.kind.isEmpty() ? nullptr : m_apps->byId(term.id);
		if (knownTerminal(QFileInfo(stripDeleted(parent->exe)).fileName()) || (a && a->terminal)) {
			if (term.kind.isEmpty())
				term = {{}, parent->name(), {}, {}, volatileReason(parent->exe),
						volatileReason(parent->exe).isEmpty() ? T::User : T::Unverified};
			term.kind = QStringLiteral("terminal");
			if (!term.name.contains(QStringLiteral("终端")) && !term.name.contains(QLatin1String("terminal"), Qt::CaseInsensitive))
				term.name = QStringLiteral("终端 ") + term.name;
			return term;
		}
	}
	return appOf(n);
}

Requester RequesterResolver::describe(qint64 leaf, const QString &target, const QString &targetCmd,
									  const QString &exe, const QString &comm)
{
	Requester r;
	QList<ProcNode> nodes = processChain(leaf, m_proc);
	const bool knownExe = !exe.isEmpty() && !exe.startsWith(u'?');
	if (!nodes.isEmpty() && knownExe && stripDeleted(nodes.first().exe) != stripDeleted(exe))
		nodes.clear(); // the pid was reused after the writer exited
	if (nodes.isEmpty() && (knownExe || !comm.isEmpty())) {
		ProcNode gone; // what the caller saw; no ancestors to walk
		gone.pid = leaf;
		gone.exe = knownExe ? exe : QString();
		gone.comm = comm;
		nodes << gone;
	}
	QList<Hit> hits;
	for (int i = 0; i < nodes.size(); ++i)
		hits << classify(nodes.at(i), i + 1 < nodes.size() ? &nodes.at(i + 1) : nullptr);
	int owner = -1;
	for (int i = 0; i < hits.size() && owner < 0; ++i)
		if (!hits.at(i).kind.isEmpty())
			owner = i;
	if (owner >= 0) {
		const Hit &h = hits.at(owner);
		r.kind = h.kind;
		r.name = h.name;
		r.icon = h.icon;
		r.id = h.id;
		r.trust = h.trust;
		r.trustNote = h.note;
		r.process = nodes.at(owner).name();
		r.pid = nodes.at(owner).pid;
	} else if (!nodes.isEmpty()) {
		const ProcNode &top = nodes.last();
		const QString unit = top.inUserManager ? cgroupUnit(top.cgroupLeaf) : QString();
		const QString appId = cgroupAppId(top.cgroupLeaf);
		const DesktopApp *a = appId.isEmpty() ? nullptr : m_apps->byId(appId);
		if (a) {
			r.kind = QStringLiteral("app");
			r.name = a->name;
			r.icon = m_apps->iconFile(a->icon);
			r.id = a->id;
			r.trust = Requester::Trust::Unverified;
			r.trustNote = QStringLiteral("只按 cgroup 名推断");
		} else if (!unit.isEmpty()) {
			r.kind = QStringLiteral("unit");
			r.name = m_apps->unitDescription(unit);
			r.id = unit;
		}
		r.process = (r.kind.isEmpty() ? nodes.first() : top).name();
		r.pid = (r.kind.isEmpty() ? nodes.first() : top).pid;
	}
	for (int i = int(nodes.size()) - 1; i >= 0; --i) {
		const ProcNode &n = nodes.at(i);
		const Hit &h = hits.at(i);
		const bool named = h.kind == QLatin1String("app") || h.kind == QLatin1String("agent");
		r.chain << ChainLink{named ? h.name : n.name(), n.pid, shlexJoin(n.argv), n.cwd};
		if (h.kind == QLatin1String("terminal") && i + 1 < nodes.size())
			r.chain[r.chain.size() - 2].label = h.name; // the terminal's own link reads 「终端 Konsole」
	}
	if (!target.isEmpty())
		r.chain << ChainLink{QFileInfo(target).fileName(), 0, targetCmd, {}};
	return r;
}

QVariantMap describeRequester(qint64 pid, const QString &target, const QString &targetCmd, const QString &exe,
							  const QString &comm)
{
	static AppIndex apps(AppDirs::fromEnvironment());
	static RequesterResolver resolver(&apps);
	return resolver.describe(pid, target, targetCmd, exe, comm).toMap();
}

} // namespace ag
