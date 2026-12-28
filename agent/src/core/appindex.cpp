#include "core/appindex.h"

#include "core/shlex.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>

namespace ag {
namespace {

QString envOr(const char *name, const QString &fallback)
{
	const QString v = qEnvironmentVariable(name);
	return v.isEmpty() ? fallback : v;
}

bool rootOwned(const QFileInfo &fi)
{
	return fi.exists() && fi.ownerId() == 0 && QFileInfo(fi.absolutePath()).ownerId() == 0;
}

// the program an Exec= line starts: skips env and VAR=value, keeps flatpak / wrappers as they are
QString execProgram(const QString &exec)
{
	const std::optional<QStringList> words = shlexSplit(exec);
	if (!words)
		return {};
	for (int i = 0; i < words->size(); ++i) {
		const QString &w = words->at(i);
		if (w == QLatin1String("env") || (w.contains(u'=') && !w.startsWith(u'/')))
			continue;
		return w;
	}
	return {};
}

QString canonicalProgram(const QString &prog)
{
	if (prog.isEmpty())
		return {};
	const QString path = prog.startsWith(u'/') ? prog : QStandardPaths::findExecutable(prog);
	return path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
}

struct Entry {
	QHash<QString, QString> keys;
};

// [Desktop Entry] only; values unescaped for \s \n \t \\ (the spec's set)
Entry parseDesktop(const QString &path)
{
	Entry e;
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024)
		return e;
	bool inMain = false;
	for (const QByteArray &raw : f.readAll().split('\n')) {
		const QString line = QString::fromUtf8(raw).trimmed();
		if (line.startsWith(u'[')) {
			inMain = line == QLatin1String("[Desktop Entry]");
			continue;
		}
		if (!inMain || line.startsWith(u'#'))
			continue;
		const int eq = line.indexOf(u'=');
		if (eq <= 0)
			continue;
		QString v = line.mid(eq + 1).trimmed();
		v.replace(QStringLiteral("\\s"), QStringLiteral(" "))
			.replace(QStringLiteral("\\n"), QStringLiteral(" "))
			.replace(QStringLiteral("\\t"), QStringLiteral(" "))
			.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
		e.keys.insert(line.left(eq).trimmed(), v);
	}
	return e;
}

QString localized(const Entry &e, const QString &key, const QString &locale)
{
	QStringList tries;
	if (!locale.isEmpty()) {
		tries << locale;
		const QString lang = locale.section(u'_', 0, 0);
		if (lang != locale)
			tries << lang;
	}
	for (const QString &t : tries) {
		const QString v = e.keys.value(key + u'[' + t + u']');
		if (!v.isEmpty())
			return v;
	}
	// beyond the spec: zh or zh_SG still gets Name[zh_CN] when the entry only has regional names
	if (!tries.isEmpty()) {
		const QString prefix = key + u'[' + tries.last() + u'_';
		QStringList regional;
		for (auto it = e.keys.cbegin(); it != e.keys.cend(); ++it)
			if (it.key().startsWith(prefix) && !it.value().isEmpty())
				regional << it.key();
		if (!regional.isEmpty()) {
			regional.sort();
			return e.keys.value(regional.first());
		}
	}
	return e.keys.value(key);
}

} // namespace

AppDirs AppDirs::fromEnvironment()
{
	AppDirs d;
	const QString home = QDir::homePath();
	d.data << envOr("XDG_DATA_HOME", home + QStringLiteral("/.local/share"));
	d.data << envOr("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share")).split(u':', Qt::SkipEmptyParts);
	for (const QString &extra : {QStringLiteral("/var/lib/flatpak/exports/share"),
								 home + QStringLiteral("/.local/share/flatpak/exports/share"),
								 QStringLiteral("/var/lib/snapd/desktop")})
		if (!d.data.contains(extra))
			d.data << extra;
	d.data.removeDuplicates();
	d.units << envOr("XDG_CONFIG_HOME", home + QStringLiteral("/.config")) + QStringLiteral("/systemd/user")
			<< QStringLiteral("/etc/systemd/user")
			<< qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/systemd/transient")
			<< home + QStringLiteral("/.local/share/systemd/user")
			<< QStringLiteral("/usr/local/lib/systemd/user") << QStringLiteral("/usr/lib/systemd/user");
	d.locale = QLocale::system().name();
	return d;
}

AppIndex::AppIndex(AppDirs dirs) : m_dirs(std::move(dirs))
{
}

void AppIndex::refresh()
{
	QList<QDateTime> stamps;
	for (const QString &d : m_dirs.data)
		stamps << QFileInfo(d + QStringLiteral("/applications")).lastModified();
	if (m_loaded && stamps == m_stamps)
		return;
	m_stamps = stamps;
	load();
	m_loaded = true;
}

void AppIndex::load()
{
	m_apps.clear();
	m_byId.clear();
	m_byExe.clear();
	m_byBase.clear();
	for (const QString &d : m_dirs.data) {
		const QString base = d + QStringLiteral("/applications/");
		QDirIterator it(base, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext()) {
			const QString path = it.next();
			QString id = path.mid(base.size());
			id.chop(8);
			id.replace(u'/', u'-');
			if (m_byId.contains(id))
				continue; // a more important dir already has it
			const Entry e = parseDesktop(path);
			if (e.keys.value(QStringLiteral("Type")) != QLatin1String("Application") ||
				e.keys.value(QStringLiteral("Hidden")) == QLatin1String("true"))
				continue;
			DesktopApp a;
			a.id = id;
			a.name = localized(e, QStringLiteral("Name"), m_dirs.locale);
			a.icon = e.keys.value(QStringLiteral("Icon"));
			a.wmClass = e.keys.value(QStringLiteral("StartupWMClass"));
			a.flatpak = e.keys.value(QStringLiteral("X-Flatpak"));
			a.terminal = e.keys.value(QStringLiteral("Categories")).split(u';').contains(QStringLiteral("TerminalEmulator"));
			a.systemFile = rootOwned(QFileInfo(path));
			const QString tryExec = e.keys.value(QStringLiteral("TryExec"));
			const QString prog = execProgram(e.keys.value(QStringLiteral("Exec")));
			a.exec = canonicalProgram(prog);
			if (a.exec.isEmpty())
				a.exec = canonicalProgram(tryExec);
			if (a.name.isEmpty())
				continue;
			const int idx = int(m_apps.size());
			m_apps << a;
			m_byId.insert(id, idx);
			if (!a.exec.isEmpty() && !m_byExe.contains(a.exec))
				m_byExe.insert(a.exec, idx);
			QStringList bases{QFileInfo(prog).fileName(), QFileInfo(tryExec).fileName(),
							  QFileInfo(a.exec).fileName(), a.wmClass.toLower()};
			bases.removeAll(QString());
			bases.removeDuplicates();
			for (const QString &b : bases)
				m_byBase[b] << idx;
		}
	}
}

const DesktopApp *AppIndex::byId(const QString &id)
{
	refresh();
	const auto it = m_byId.constFind(id);
	return it == m_byId.cend() ? nullptr : &m_apps.at(*it);
}

const DesktopApp *AppIndex::byExe(const QString &canonicalExe)
{
	refresh();
	const auto it = m_byExe.constFind(canonicalExe);
	return it == m_byExe.cend() ? nullptr : &m_apps.at(*it);
}

const DesktopApp *AppIndex::byBasename(const QString &basename)
{
	refresh();
	const QList<int> hits = m_byBase.value(basename);
	return hits.size() == 1 ? &m_apps.at(hits.first()) : nullptr;
}

QString AppIndex::iconFile(const QString &icon) const
{
	if (icon.isEmpty())
		return {};
	auto good = [](const QString &p) {
		const QFileInfo fi(p);
		return fi.isFile() && fi.size() < 2 * 1024 * 1024 &&
			   (p.endsWith(QLatin1String(".png")) || p.endsWith(QLatin1String(".svg")));
	};
	if (icon.startsWith(u'/'))
		return good(icon) ? icon : QString();
	if (icon.contains(u'/'))
		return {};
	static const QStringList sub{
		QStringLiteral("icons/hicolor/scalable/apps"), QStringLiteral("icons/hicolor/256x256/apps"),
		QStringLiteral("icons/hicolor/128x128/apps"),  QStringLiteral("icons/hicolor/64x64/apps"),
		QStringLiteral("icons/hicolor/48x48/apps"),	   QStringLiteral("icons/breeze/apps/48"),
		QStringLiteral("icons/hicolor/32x32/apps"),	   QStringLiteral("pixmaps")};
	for (const QString &s : sub)
		for (const QString &d : m_dirs.data)
			for (const char *ext : {".svg", ".png"}) {
				const QString p = d + u'/' + s + u'/' + icon + QLatin1String(ext);
				if (good(p))
					return p;
			}
	return {};
}

QString AppIndex::unitDescription(const QString &unit) const
{
	QStringList names{unit};
	const int at = unit.indexOf(u'@');
	if (at > 0)
		names << unit.left(at + 1) + unit.section(u'.', -1).prepend(u'.');
	for (const QString &n : names)
		for (const QString &d : m_dirs.units) {
			QFile f(d + u'/' + n);
			if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024)
				continue;
			for (const QByteArray &raw : f.readAll().split('\n')) {
				const QString line = QString::fromUtf8(raw).trimmed();
				if (line.startsWith(QLatin1String("Description=")))
					return line.mid(12).trimmed();
			}
		}
	return {};
}

} // namespace ag
