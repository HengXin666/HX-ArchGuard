#include "core/trust.h"

#include "core/realpath.h"
#include "core/toml_lite.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <fnmatch.h>

static void initTrustResource()
{
	Q_INIT_RESOURCE(rules);
}

namespace ag
{
namespace
{

const QSet<QString> kKeys = {QStringLiteral("id"),		QStringLiteral("title"),
							 QStringLiteral("actions"), QStringLiteral("requesters"),
							 QStringLiteral("program"), QStringLiteral("args")};

bool isPkexecAction(const QString &action)
{
	return action == QLatin1String("org.freedesktop.policykit.exec") ||
		   action.startsWith(QLatin1String("org.archlinux.pkexec"));
}

bool pathMatch(const QString &pattern, const QString &text)
{
	return ::fnmatch(pattern.toUtf8().constData(), text.toUtf8().constData(), FNM_PATHNAME) == 0;
}

bool actionMatch(const QStringList &patterns, const QString &action)
{
	for (const QString &p : patterns)
		if (::fnmatch(p.toUtf8().constData(), action.toUtf8().constData(), 0) == 0)
			return true;
	return false;
}

// a path argument must name a file of the user's own with no symlink on the way, so a planted link
// or hard link cannot point the trusted command at a system file
bool ownPath(const QString &arg, qint64 myUid)
{
	if (!arg.startsWith(u'/'))
		return true;
	if (lenientRealpath(arg) != QDir::cleanPath(arg))
		return false;
	const QFileInfo fi(arg);
	return fi.exists() && qint64(fi.ownerId()) == myUid;
}

QString expandHome(const QString &s, const QString &home)
{
	if (s == QLatin1String("~"))
		return home;
	if (s.startsWith(QLatin1String("~/")))
		return home + s.mid(1);
	return s;
}

QStringList strings(const QVariant &v, const QString &home)
{
	QStringList out;
	for (const QVariant &x : v.toList())
		out << expandHome(x.toString(), home);
	return out;
}

bool fail(QString *error, const QString &text)
{
	if (error)
		*error = text;
	return false;
}

bool validate(const TrustEntry &e, QString *error)
{
	if (e.id.isEmpty() || e.actions.isEmpty())
		return fail(error, QStringLiteral("a trust entry needs id and actions"));
	if (e.requesters.isEmpty())
		return fail(error, QStringLiteral("trust %1: requesters is required").arg(e.id));
	for (const QString &r : e.requesters)
		if (!r.startsWith(u'/'))
			return fail(error,
						QStringLiteral("trust %1: requester %2 is not absolute").arg(e.id, r));
	bool pkexec = false;
	for (const QString &a : e.actions) {
		if (a.startsWith(QLatin1String("org.hx.archguard")) ||
			pathMatch(a, QStringLiteral("org.hx.archguard.x")))
			return fail(
				error,
				QStringLiteral("trust %1: ArchGuard's own actions cannot be trusted").arg(e.id));
		if (isPkexecAction(a) || pathMatch(a, QStringLiteral("org.freedesktop.policykit.exec")))
			pkexec = true;
	}
	if (pkexec && (e.program.isEmpty() || e.args.isEmpty()))
		return fail(error, QStringLiteral("trust %1: pkexec needs program and args").arg(e.id));
	if (!e.program.isEmpty() && !e.program.startsWith(u'/'))
		return fail(error, QStringLiteral("trust %1: program must be an absolute path").arg(e.id));
	return true;
}

} // namespace

TrustSubject trustSubjectOf(const AuthRequest &req, bool sessionActive)
{
	TrustSubject s;
	s.action = req.actionId;
	s.requester = req.details.value(QStringLiteral("requester"));
	bool ok = false;
	const qint64 uid = req.details.value(QStringLiteral("requester-uid")).toLongLong(&ok);
	s.requesterUid = ok ? uid : -1;
	s.sessionActive = sessionActive;
	if (!req.program().isEmpty()) {
		s.program = lenientRealpath(req.program());
		s.args = req.argv().mid(1);
	}
	return s;
}

std::optional<QList<TrustEntry>> parseTrust(const QString &text, const QString &home,
											QStringList *disabled, QString *error)
{
	auto doc = parseTomlLite(text, error);
	if (!doc)
		return std::nullopt;
	if (disabled) {
		disabled->clear();
		for (const QVariant &x : doc->top.value(QStringLiteral("disable")).toList())
			*disabled << x.toString();
	}
	QList<TrustEntry> out;
	for (const QVariantMap &d : doc->arrays.value(QStringLiteral("trust"))) {
		for (auto it = d.begin(); it != d.end(); ++it) {
			if (!kKeys.contains(it.key())) {
				fail(error, QStringLiteral("trust %1 has unknown key %2")
								.arg(d.value(QStringLiteral("id")).toString(), it.key()));
				return std::nullopt;
			}
		}
		TrustEntry e;
		e.id = d.value(QStringLiteral("id")).toString();
		e.title = d.value(QStringLiteral("title"), e.id).toString();
		e.actions = strings(d.value(QStringLiteral("actions")), home);
		e.requesters = strings(d.value(QStringLiteral("requesters")), home);
		e.program = expandHome(d.value(QStringLiteral("program")).toString(), home);
		e.args = strings(d.value(QStringLiteral("args")), home);
		if (!validate(e, error))
			return std::nullopt;
		out << e;
	}
	return out;
}

QString builtinTrustText()
{
	static const bool once = (initTrustResource(), true);
	Q_UNUSED(once);
	QFile f(QStringLiteral(":/hx-archguard/trust.toml"));
	if (!f.open(QIODevice::ReadOnly))
		return {};
	return QString::fromUtf8(f.readAll());
}

QString userTrustPath()
{
	QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
	if (base.isEmpty())
		base = QDir::homePath() + QStringLiteral("/.config");
	return base + QStringLiteral("/hx-polkit-agent/trust.toml");
}

LoadedTrust loadTrust(const QString &userFile, const QString &defaultText, const QString &home)
{
	LoadedTrust out;
	const QString h = lenientRealpath(home.isEmpty() ? QDir::homePath() : home);
	auto base =
		parseTrust(defaultText.isNull() ? builtinTrustText() : defaultText, h, nullptr, &out.error);
	if (!base)
		return out;
	out.entries = *base;
	if (userFile.isEmpty() || !QFileInfo::exists(userFile))
		return out;
	QFile f(userFile);
	if (!f.open(QIODevice::ReadOnly)) {
		out.userError = f.errorString();
		return out;
	}
	QStringList disabled;
	auto extra = parseTrust(QString::fromUtf8(f.readAll()), h, &disabled, &out.userError);
	if (!extra)
		return out;
	QList<TrustEntry> kept;
	for (const TrustEntry &e : std::as_const(out.entries))
		if (!disabled.contains(e.id))
			kept << e;
	out.entries = kept + *extra;
	return out;
}

const TrustEntry *TrustPolicy::match(const TrustSubject &s, qint64 myUid) const
{
	if (myUid < 0 || s.requesterUid != myUid || !s.sessionActive || s.requester.isEmpty())
		return nullptr;
	if (s.requester.endsWith(QLatin1String(" (deleted)")))
		return nullptr; // the binary was replaced under the running process
	for (const TrustEntry &e : m_entries) {
		if (!actionMatch(e.actions, s.action))
			continue;
		bool who = false;
		for (const QString &r : e.requesters)
			who = who || pathMatch(r, s.requester);
		if (!who)
			continue;
		if (e.program.isEmpty() != s.program.isEmpty())
			continue; // a D-Bus entry never covers pkexec, a pkexec entry never covers a D-Bus
					  // action
		if (!e.program.isEmpty()) {
			if (lenientRealpath(e.program) != s.program || e.args.size() != s.args.size())
				continue;
			bool args = true;
			for (int i = 0; i < e.args.size() && args; ++i)
				args = pathMatch(e.args.at(i), s.args.at(i)) && ownPath(s.args.at(i), myUid);
			if (!args)
				continue;
		}
		return &e;
	}
	return nullptr;
}

} // namespace ag
