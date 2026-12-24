// Risk classification from rules.toml: built-in rules plus ~/.config/hx-polkit-agent/rules.toml
#pragma once

#include "core/request.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace ag {

struct Rule {
	QString id, title;
	QStringList actions, programs;
	QString paths = QStringLiteral("any"); // any | outside_home
	bool operandsArePaths = false;
	bool skipFirstOperand = false;
};

struct Risk {
	bool high = false;
	QString ruleId, title;
	QStringList reasons;
};

// nullopt and *error for unknown keys, a missing id / actions, or a bad paths value
std::optional<QList<Rule>> parseRules(const QString &text, QStringList *disabled = nullptr,
									  QString *error = nullptr);
QString builtinRulesText();
QString userRulesPath(); // $XDG_CONFIG_HOME/hx-polkit-agent/rules.toml

struct LoadedRules {
	QList<Rule> rules;
	bool ok = true;		  // the built-in text parsed
	QString userError;	  // set when the user file was ignored
	QString error;		  // set when the built-in text is broken
};
// A broken user file is ignored as a whole and never relaxes the built-in rules
LoadedRules loadRules(const QString &userFile = {}, const QString &defaultText = {});

class RiskClassifier {
public:
	explicit RiskClassifier(QList<Rule> rules, const QString &home = {});
	Risk classify(const AuthRequest &req) const;
	const QString &home() const
	{
		return m_home;
	}

private:
	std::optional<QString> match(const Rule &rule, const AuthRequest &req) const;
	QStringList outsideHomePaths(const Rule &rule, const AuthRequest &req) const;
	bool insideHome(QString value) const;

	QList<Rule> m_rules;
	QString m_home;
};

} // namespace ag
