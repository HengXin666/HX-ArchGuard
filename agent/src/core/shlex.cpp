#include "core/shlex.h"

namespace ag {

std::optional<QStringList> shlexSplit(const QString &s)
{
	QStringList out;
	QString cur;
	bool inWord = false;
	enum { None, Single, Double } quote = None;
	for (int i = 0; i < s.size(); ++i) {
		const QChar c = s.at(i);
		if (quote == Single) {
			if (c == u'\'')
				quote = None;
			else
				cur += c;
			continue;
		}
		if (quote == Double) {
			if (c == u'"') {
				quote = None;
			} else if (c == u'\\' && i + 1 < s.size() &&
					   (s.at(i + 1) == u'"' || s.at(i + 1) == u'\\')) {
				cur += s.at(++i);
			} else {
				cur += c;
			}
			continue;
		}
		if (c.isSpace() && c.unicode() < 128) {
			if (inWord) {
				out << cur;
				cur.clear();
				inWord = false;
			}
			continue;
		}
		inWord = true;
		if (c == u'\'') {
			quote = Single;
		} else if (c == u'"') {
			quote = Double;
		} else if (c == u'\\') {
			if (i + 1 >= s.size())
				return std::nullopt;
			cur += s.at(++i);
		} else {
			cur += c;
		}
	}
	if (quote != None)
		return std::nullopt;
	if (inWord)
		out << cur;
	return out;
}

static bool safeChar(QChar c)
{
	const char16_t u = c.unicode();
	if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9'))
		return true;
	return QStringView(u"_@%+=:,./-").contains(c);
}

QString shlexQuote(const QString &s)
{
	if (s.isEmpty())
		return QStringLiteral("''");
	bool safe = true;
	for (QChar c : s)
		safe = safe && safeChar(c);
	if (safe)
		return s;
	QString escaped = s;
	escaped.replace(u'\'', QStringLiteral("'\"'\"'"));
	return u'\'' + escaped + u'\'';
}

QString shlexJoin(const QStringList &args)
{
	QStringList quoted;
	for (const QString &a : args)
		quoted << shlexQuote(a);
	return quoted.join(u' ');
}

} // namespace ag
