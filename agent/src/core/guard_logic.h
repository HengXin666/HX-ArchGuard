// Pure home-guard helpers: event and rule types, wording, temp-name detection, rule matching
#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>

namespace ag {

// org.hx.ArchGuard1.Home Event(t id, s op, s name, u pid, u uid, s exe, s comm, s verdict, t time_usec)
struct HomeEvent {
	quint64 id = 0;
	QString op, name;
	quint32 pid = 0, uid = 0;
	QString exe, comm, verdict;
	quint64 timeUsec = 0;
};

// ListRules() -> a(ssss): (id, exe, pattern, decision)
struct GuardRule {
	QString id, exe, pattern, decision;
};

QString opLabel(const QString &op);		  // mkdir -> 文件夹
QString verdictLabel(const QString &v);	  // denied -> 已拦截
QString programLabel(const HomeEvent &e); // basename of exe, comm when unknown
bool exeKnown(const QString &exe);		  // daemon reports ?name when the binary cannot be found
QString cardSentence(const HomeEvent &e); // <程序> 想在主目录创建 <名字> (<类型>)

// Looks like a temp, lock or atomic-save file whose exact name will not come back
bool looksTemporary(const QString &name);
// "prefix*" for such a name, empty when no useful prefix exists; at most 32 bytes before the *
QString suggestPrefix(const QString &name);

bool patternMatches(const QString &pattern, const QString &name);
// the rule that decides like the daemon: any deny wins, then any allow; nullptr = outside the lists
const GuardRule *decidingRule(const QList<GuardRule> &rules, const QString &exe, const QString &name);

QVariantMap eventRow(const HomeEvent &e);
QVariantMap ruleRow(const GuardRule &r);

} // namespace ag
