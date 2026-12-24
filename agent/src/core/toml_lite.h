// The TOML subset rules.toml uses: comments, key = string / bool / integer / array of those, [[table]] arrays
#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QVariantMap>
#include <optional>

namespace ag {

struct TomlDoc {
	QVariantMap top;
	QMap<QString, QList<QVariantMap>> arrays; // [[name]] -> its tables in order
};

// nullopt (and *error) on anything outside the subset, so a bad user file is ignored as a whole
std::optional<TomlDoc> parseTomlLite(const QString &text, QString *error = nullptr);

} // namespace ag
