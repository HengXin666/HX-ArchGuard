#include "core/toml_lite.h"

namespace ag {
namespace {

class Parser {
public:
	explicit Parser(const QString &t) : s(t)
	{
	}

	std::optional<TomlDoc> run(QString *error)
	{
		TomlDoc doc;
		QVariantMap *table = &doc.top;
		while (true) {
			skipBlank();
			if (pos >= s.size())
				break;
			if (s.at(pos) == u'[') {
				if (!s.mid(pos).startsWith(u"[["))
					return fail(error, QStringLiteral("only [[table]] arrays are supported"));
				pos += 2;
				const QString name = bareKey();
				if (name.isEmpty() || !s.mid(pos).startsWith(u"]]"))
					return fail(error, QStringLiteral("bad table header"));
				pos += 2;
				if (!endOfLine())
					return fail(error, QStringLiteral("text after table header"));
				auto &list = doc.arrays[name];
				list.append(QVariantMap{});
				table = &list.last();
				continue;
			}
			const QString key = bareKey();
			if (key.isEmpty())
				return fail(error, QStringLiteral("expected a key"));
			skipSpaces();
			if (pos >= s.size() || s.at(pos) != u'=')
				return fail(error, QStringLiteral("expected = after ") + key);
			++pos;
			skipSpaces();
			auto v = value();
			if (!v)
				return fail(error, err.isEmpty() ? QStringLiteral("bad value for ") + key : err);
			if (table->contains(key))
				return fail(error, QStringLiteral("duplicate key ") + key);
			table->insert(key, *v);
			if (!endOfLine())
				return fail(error, QStringLiteral("text after value of ") + key);
		}
		return doc;
	}

private:
	std::optional<TomlDoc> fail(QString *error, const QString &msg)
	{
		if (error) {
			const int line = s.left(pos).count(u'\n') + 1;
			*error = QStringLiteral("line %1: %2").arg(line).arg(msg);
		}
		return std::nullopt;
	}

	void skipSpaces()
	{
		while (pos < s.size() && (s.at(pos) == u' ' || s.at(pos) == u'\t'))
			++pos;
	}

	void skipComment()
	{
		if (pos < s.size() && s.at(pos) == u'#')
			while (pos < s.size() && s.at(pos) != u'\n')
				++pos;
	}

	// spaces, comments and newlines (inside arrays and between statements)
	void skipBlank()
	{
		while (pos < s.size()) {
			skipSpaces();
			skipComment();
			if (pos < s.size() && (s.at(pos) == u'\n' || s.at(pos) == u'\r'))
				++pos;
			else
				break;
		}
	}

	bool endOfLine()
	{
		skipSpaces();
		skipComment();
		if (pos >= s.size())
			return true;
		if (s.at(pos) == u'\r')
			++pos;
		if (pos < s.size() && s.at(pos) == u'\n') {
			++pos;
			return true;
		}
		return false;
	}

	QString bareKey()
	{
		skipSpaces();
		const int start = pos;
		while (pos < s.size()) {
			const QChar c = s.at(pos);
			if (c.isLetterOrNumber() || c == u'_' || c == u'-')
				++pos;
			else
				break;
		}
		const QString k = s.mid(start, pos - start);
		skipSpaces();
		return k;
	}

	std::optional<QVariant> value()
	{
		if (pos >= s.size())
			return std::nullopt;
		const QChar c = s.at(pos);
		if (c == u'"')
			return basicString();
		if (c == u'\'')
			return literalString();
		if (c == u'[')
			return array();
		if (s.mid(pos).startsWith(u"true")) {
			pos += 4;
			return QVariant(true);
		}
		if (s.mid(pos).startsWith(u"false")) {
			pos += 5;
			return QVariant(false);
		}
		const int start = pos;
		if (c == u'-' || c == u'+')
			++pos;
		while (pos < s.size() && (s.at(pos).isDigit() || s.at(pos) == u'_'))
			++pos;
		bool ok = false;
		const qlonglong n = s.mid(start, pos - start).remove(u'_').toLongLong(&ok);
		if (!ok)
			return std::nullopt;
		return QVariant(n);
	}

	std::optional<QVariant> basicString()
	{
		++pos;
		QString out;
		while (pos < s.size()) {
			const QChar c = s.at(pos++);
			if (c == u'"')
				return QVariant(out);
			if (c == u'\n')
				break;
			if (c != u'\\') {
				out += c;
				continue;
			}
			if (pos >= s.size())
				break;
			const QChar e = s.at(pos++);
			switch (e.unicode()) {
			case 'n': out += u'\n'; break;
			case 't': out += u'\t'; break;
			case 'r': out += u'\r'; break;
			case '"': out += u'"'; break;
			case '\\': out += u'\\'; break;
			case 'u':
			case 'U': {
				const int len = e == u'u' ? 4 : 8;
				bool ok = false;
				const uint cp = s.mid(pos, len).toUInt(&ok, 16);
				if (!ok)
					return std::nullopt;
				pos += len;
				const char32_t ch = cp;
				out += QString::fromUcs4(&ch, 1);
				break;
			}
			default: err = QStringLiteral("unknown escape"); return std::nullopt;
			}
		}
		err = QStringLiteral("unterminated string");
		return std::nullopt;
	}

	std::optional<QVariant> literalString()
	{
		const int end = s.indexOf(u'\'', pos + 1);
		const int nl = s.indexOf(u'\n', pos + 1);
		if (end < 0 || (nl >= 0 && nl < end)) {
			err = QStringLiteral("unterminated string");
			return std::nullopt;
		}
		const QString out = s.mid(pos + 1, end - pos - 1);
		pos = end + 1;
		return QVariant(out);
	}

	std::optional<QVariant> array()
	{
		++pos;
		QVariantList out;
		while (true) {
			skipBlank();
			if (pos >= s.size())
				return std::nullopt;
			if (s.at(pos) == u']') {
				++pos;
				return QVariant(out);
			}
			auto v = value();
			if (!v)
				return std::nullopt;
			out << *v;
			skipBlank();
			if (pos < s.size() && s.at(pos) == u',')
				++pos;
			else if (pos < s.size() && s.at(pos) != u']')
				return std::nullopt;
		}
	}

	const QString &s;
	int pos = 0;
	QString err;
};

} // namespace

std::optional<TomlDoc> parseTomlLite(const QString &text, QString *error)
{
	return Parser(text).run(error);
}

} // namespace ag
