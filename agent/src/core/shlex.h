// POSIX shell word splitting and quoting compatible with Python's shlex.split / shlex.quote
#pragma once

#include <QString>
#include <QStringList>
#include <optional>

namespace ag {

// nullopt on an unclosed quote or a trailing escape
std::optional<QStringList> shlexSplit(const QString &s);
QString shlexQuote(const QString &s);
QString shlexJoin(const QStringList &args);

} // namespace ag
