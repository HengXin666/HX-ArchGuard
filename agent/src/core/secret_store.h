// Saved password in the Secret Service (KWallet) through secret-tool; the password only travels over stdin/stdout
#pragma once

#include "core/controller_types.h"

#include <QMap>

namespace ag {

class SecretToolStore : public SecretStore {
public:
	explicit SecretToolStore(QString tool = {});
	std::optional<QString> get(const QString &user) override;
	bool store(const QString &user, const QString &password) override;
	void clear(const QString &user) override;

	// the attributes shared with the Python agent, so a saved password carries over
	static QStringList attributes(const QString &user);

private:
	QString m_tool;
};

// mock mode and tests; never touches the keyring
class MemorySecretStore : public SecretStore {
public:
	explicit MemorySecretStore(QMap<QString, QString> initial = {}) : data(std::move(initial))
	{
	}
	std::optional<QString> get(const QString &user) override
	{
		if (!data.contains(user))
			return std::nullopt;
		return data.value(user);
	}
	bool store(const QString &user, const QString &password) override
	{
		data.insert(user, password);
		return true;
	}
	void clear(const QString &user) override
	{
		data.remove(user);
	}

	QMap<QString, QString> data;
};

} // namespace ag
