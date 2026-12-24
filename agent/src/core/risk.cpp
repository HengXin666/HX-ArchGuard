#include "core/risk.h"

#include "core/realpath.h"
#include "core/toml_lite.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <fnmatch.h>

// the rules resource lives in a static library: pull it in explicitly
static void initRulesResource()
{
	Q_INIT_RESOURCE(rules);
}

namespace ag {
namespace {

const QSet<QString> kKeys = {QStringLiteral("id"),		 QStringLiteral("title"),
							 QStringLiteral("actions"),	 QStringLiteral("programs"),
							 QStringLiteral("paths"),	 QStringLiteral("operands_are_paths"),
							 QStringLiteral("skip_first_operand")};

bool globMatch(const QString &pattern, const QString &text)
{
	return ::fnmatch(pattern.toUtf8().constData(), text.toUtf8().constData(), 0) == 0;
}

bool anyMatch(const QStringList &patterns, const QString &text)
{
	for (const QString &p : patterns)
		if (globMatch(p, text))
			return true;
	return false;
}

QStringList strings(const QVariant &v)
{
	QStringList out;
	for (const QVariant &x : v.toList())
		out << x.toString();
	return out;
}

} // namespace

std::optional<QList<Rule>> parseRules(const QString &text, QStringList *disabled, QString *error)
{
	auto doc = parseTomlLite(text, error);
	if (!doc)
		return std::nullopt;
	if (disabled)
		*disabled = strings(doc->top.value(QStringLiteral("disable")));
	QList<Rule> out;
	for (const QVariantMap &d : doc->arrays.value(QStringLiteral("rule"))) {
		for (auto it = d.begin(); it != d.end(); ++it) {
			if (!kKeys.contains(it.key())) {
				if (error)
					*error = QStringLiteral("rule %1 has unknown key %2")
								 .arg(d.value(QStringLiteral("id")).toString(), it.key());
				return std::nullopt;
			}
		}
		Rule r;
		r.id = d.value(QStringLiteral("id")).toString();
		r.actions = strings(d.value(QStringLiteral("actions")));
		if (r.id.isEmpty() || r.actions.isEmpty()) {
			if (error)
				*error = QStringLiteral("a rule needs id and actions");
			return std::nullopt;
		}
		r.title = d.value(QStringLiteral("title"), r.id).toString();
		r.programs = strings(d.value(QStringLiteral("programs")));
		r.paths = d.value(QStringLiteral("paths"), QStringLiteral("any")).toString();
		if (r.paths != QLatin1String("any") && r.paths != QLatin1String("outside_home")) {
			if (error)
				*error = QStringLiteral("rule %1: paths must be any or outside_home").arg(r.id);
			return std::nullopt;
		}
		r.operandsArePaths = d.value(QStringLiteral("operands_are_paths")).toBool();
		r.skipFirstOperand = d.value(QStringLiteral("skip_first_operand")).toBool();
		out << r;
	}
	return out;
}

QString builtinRulesText()
{
	static const bool once = (initRulesResource(), true);
	Q_UNUSED(once);
	QFile f(QStringLiteral(":/hx-archguard/rules.toml"));
	if (!f.open(QIODevice::ReadOnly))
		return {};
	return QString::fromUtf8(f.readAll());
}

QString userRulesPath()
{
	QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
	if (base.isEmpty())
		base = QDir::homePath() + QStringLiteral("/.config");
	return base + QStringLiteral("/hx-polkit-agent/rules.toml");
}

LoadedRules loadRules(const QString &userFile, const QString &defaultText)
{
	LoadedRules out;
	auto base = parseRules(defaultText.isNull() ? builtinRulesText() : defaultText, nullptr, &out.error);
	if (!base) {
		out.ok = false;
		return out;
	}
	out.rules = *base;
	if (userFile.isEmpty() || !QFileInfo::exists(userFile))
		return out;
	QFile f(userFile);
	if (!f.open(QIODevice::ReadOnly)) {
		out.userError = f.errorString();
		return out;
	}
	QStringList disabled;
	auto extra = parseRules(QString::fromUtf8(f.readAll()), &disabled, &out.userError);
	if (!extra)
		return out;
	QList<Rule> kept;
	for (const Rule &r : std::as_const(out.rules))
		if (!disabled.contains(r.id))
			kept << r;
	out.rules = kept + *extra;
	return out;
}

RiskClassifier::RiskClassifier(QList<Rule> rules, const QString &home)
	: m_rules(std::move(rules)), m_home(lenientRealpath(home.isEmpty() ? QDir::homePath() : home))
{
}

Risk RiskClassifier::classify(const AuthRequest &req) const
{
	for (const Rule &rule : m_rules) {
		if (auto reason = match(rule, req)) {
			Risk r{true, rule.id, rule.title, {}};
			if (!reason->isEmpty())
				r.reasons << *reason;
			return r;
		}
	}
	return {};
}

std::optional<QString> RiskClassifier::match(const Rule &rule, const AuthRequest &req) const
{
	if (!anyMatch(rule.actions, req.actionId))
		return std::nullopt;
	if (!req.program().isEmpty()) {
		if (!rule.programs.isEmpty() && !anyMatch(rule.programs, QFileInfo(req.program()).fileName()))
			return std::nullopt;
	} else if (rule.paths == QLatin1String("outside_home")) {
		return std::nullopt; // no command line, no paths to judge
	}
	if (rule.paths == QLatin1String("outside_home")) {
		const QStringList outside = outsideHomePaths(rule, req);
		if (outside.isEmpty())
			return std::nullopt;
		return QStringLiteral("家目录之外: ") + outside.mid(0, 3).join(QStringLiteral(", "));
	}
	return QString();
}

QStringList RiskClassifier::outsideHomePaths(const Rule &rule, const AuthRequest &req) const
{
	QStringList argv = req.argv();
	if (!argv.isEmpty())
		argv.removeFirst();
	QStringList operands;
	bool endOpts = false;
	for (const QString &arg : argv) {
		if (!endOpts && arg == QLatin1String("--")) {
			endOpts = true;
			continue;
		}
		if (!endOpts && arg.startsWith(u'-') && arg != QLatin1String("-")) {
			if (arg.contains(u'=')) // --target-directory=/etc
				operands << arg.section(u'=', 1);
			continue;
		}
		operands << arg;
	}
	if (rule.skipFirstOperand && !operands.isEmpty())
		operands.removeFirst();
	QStringList out;
	for (const QString &op : std::as_const(operands)) {
		// dd of=/dev/sda
		const QString value = (op.contains(u'=') && !op.startsWith(u'/')) ? op.section(u'=', 1) : op;
		if (value.isEmpty())
			continue;
		const bool looksLikePath =
			value.contains(u'/') || value.startsWith(u'~') || value.startsWith(u'.');
		if (!looksLikePath && !rule.operandsArePaths)
			continue;
		if (!insideHome(value))
			out << value;
	}
	return out;
}

bool RiskClassifier::insideHome(QString value) const
{
	if (value.startsWith(QStringLiteral("~/")) || value == QLatin1String("~"))
		value = m_home + value.mid(1);
	if (!value.startsWith(u'/'))
		return false; // relative: the pkexec working directory is unknown
	// $HOME itself is not inside: `rm -rf ~` stays high risk
	return lenientRealpath(value).startsWith(m_home + u'/');
}

} // namespace ag
