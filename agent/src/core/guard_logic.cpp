#include "core/guard_logic.h"

#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>

namespace ag {

QString opLabel(const QString &op)
{
	if (op == QLatin1String("mkdir"))
		return QStringLiteral("文件夹");
	if (op == QLatin1String("create"))
		return QStringLiteral("文件");
	if (op == QLatin1String("mknod"))
		return QStringLiteral("特殊文件");
	if (op == QLatin1String("symlink"))
		return QStringLiteral("符号链接");
	if (op == QLatin1String("link"))
		return QStringLiteral("硬链接");
	if (op == QLatin1String("rename"))
		return QStringLiteral("改名而来");
	return op;
}

QString verdictLabel(const QString &v)
{
	if (v == QLatin1String("allowed"))
		return QStringLiteral("已允许");
	if (v == QLatin1String("would-deny"))
		return QStringLiteral("会被拦截");
	if (v == QLatin1String("denied"))
		return QStringLiteral("已拦截");
	return v;
}

bool exeKnown(const QString &exe)
{
	return exe.startsWith(u'/');
}

QString programLabel(const HomeEvent &e)
{
	if (exeKnown(e.exe))
		return QFileInfo(e.exe).fileName();
	return e.comm.isEmpty() ? e.exe.mid(1) : e.comm;
}

QString cardSentence(const HomeEvent &e)
{
	return QStringLiteral("%1 想在主目录创建 %2 (%3)").arg(programLabel(e), e.name, opLabel(e.op));
}

namespace {

const QRegularExpression &tempWord()
{
	static const QRegularExpression re(
		QStringLiteral("^(tmp|temp|lock|lck|swp|swx|part|partial|new|bak|old|crdownload)$"),
		QRegularExpression::CaseInsensitiveOption);
	return re;
}

// 3+ digits (pid, timestamp), or 6+ characters mixing digits with letters or all hex: mkstemp suffixes
bool randomToken(const QString &t)
{
	static const QRegularExpression digits(QStringLiteral("^[0-9]{3,}$"));
	if (digits.match(t).hasMatch())
		return true;
	if (t.size() < 6)
		return false;
	static const QRegularExpression alnum(QStringLiteral("^[A-Za-z0-9]+$"));
	static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]+$"));
	if (!alnum.match(t).hasMatch())
		return false;
	bool digit = false, letter = false;
	for (QChar c : t) {
		digit = digit || c.isDigit();
		letter = letter || c.isLetter();
	}
	return (digit && letter) || hex.match(t).hasMatch();
}

bool isSep(QChar c)
{
	return c == u'.' || c == u'-' || c == u'_' || c == u'~' || c == u'#';
}

// index where the volatile tail (temp words and random tokens, with their separators) starts; -1 if none
int volatileTail(const QString &name)
{
	int end = int(name.size());
	int cut = -1;
	while (end > 0) {
		int start = end;
		while (start > 0 && !isSep(name.at(start - 1)))
			--start;
		const QString token = name.mid(start, end - start);
		if (start == 0 || !(tempWord().match(token).hasMatch() || randomToken(token)))
			break;
		cut = start - 1; // keep the separator in the prefix
		end = start - 1;
		while (end > 0 && isSep(name.at(end - 1)))
			--end;
	}
	return cut;
}

QString truncateUtf8(const QString &s, int maxBytes)
{
	QString out;
	int bytes = 0;
	for (int i = 0; i < s.size(); ++i) {
		const int len = s.at(i).isHighSurrogate() && i + 1 < s.size() ? 2 : 1;
		const int b = int(s.mid(i, len).toUtf8().size());
		if (bytes + b > maxBytes)
			break;
		out += s.mid(i, len);
		bytes += b;
		i += len - 1;
	}
	return out;
}

} // namespace

bool looksTemporary(const QString &name)
{
	if (name.endsWith(u'~') || (name.startsWith(u'#') && name.endsWith(u'#')) ||
		name.startsWith(QStringLiteral(".~lock.")) || name.startsWith(QStringLiteral(".goutputstream-")))
		return true;
	return volatileTail(name) > 0;
}

QString suggestPrefix(const QString &name)
{
	if (!looksTemporary(name))
		return {};
	QString stem;
	if (name.startsWith(QStringLiteral(".~lock.")))
		stem = QStringLiteral(".~lock.");
	else if (name.startsWith(QStringLiteral(".goutputstream-")))
		stem = QStringLiteral(".goutputstream-");
	else if (const int cut = volatileTail(name); cut > 0)
		stem = name.left(cut + 1);
	else if (name.endsWith(u'~'))
		stem = name.left(name.size() - 1);
	stem = truncateUtf8(stem, 32);
	if (stem.size() < 2 || stem == QLatin1String(".") || stem == name)
		return {};
	return stem + u'*';
}

bool patternMatches(const QString &pattern, const QString &name)
{
	if (pattern == QLatin1String("*"))
		return true;
	if (pattern.endsWith(u'*'))
		return name.startsWith(pattern.left(pattern.size() - 1));
	return pattern == name;
}

const GuardRule *decidingRule(const QList<GuardRule> &rules, const QString &exe, const QString &name)
{
	const GuardRule *allow = nullptr;
	for (const GuardRule &r : rules) {
		if ((r.exe != QLatin1String("*") && r.exe != exe) || !patternMatches(r.pattern, name))
			continue;
		if (r.decision == QLatin1String("deny"))
			return &r;
		if (r.decision == QLatin1String("allow") && !allow)
			allow = &r;
	}
	return allow;
}

QVariantMap eventRow(const HomeEvent &e)
{
	const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(e.timeUsec / 1000));
	return {{QStringLiteral("id"), QString::number(e.id)},
			{QStringLiteral("time"), t.toString(QStringLiteral("MM-dd HH:mm:ss"))},
			{QStringLiteral("program"), programLabel(e)},
			{QStringLiteral("exe"), e.exe},
			{QStringLiteral("name"), e.name},
			{QStringLiteral("op"), opLabel(e.op)},
			{QStringLiteral("verdict"), e.verdict},
			{QStringLiteral("verdictText"), verdictLabel(e.verdict)},
			{QStringLiteral("pid"), e.pid}};
}

QVariantMap ruleRow(const GuardRule &r)
{
	return {{QStringLiteral("id"), r.id},
			{QStringLiteral("exe"), r.exe},
			{QStringLiteral("pattern"), r.pattern},
			{QStringLiteral("decision"), r.decision},
			{QStringLiteral("decisionText"),
			 r.decision == QLatin1String("allow") ? QStringLiteral("允许") : QStringLiteral("拒绝")}};
}

} // namespace ag
