#include "core/secret_store.h"

#include "core/log.h"

#include <QProcess>
#include <QStandardPaths>

namespace ag {
namespace {

constexpr int kTimeoutMs = 20000; // the first KWallet unlock may wait for the user
const QString kApp = QStringLiteral("hx-polkit-agent");

} // namespace

SecretToolStore::SecretToolStore(QString tool) : m_tool(std::move(tool))
{
	if (m_tool.isEmpty())
		m_tool = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
	if (m_tool.isEmpty())
		m_tool = QStringLiteral("secret-tool");
}

QStringList SecretToolStore::attributes(const QString &user)
{
	return {QStringLiteral("application"), kApp, QStringLiteral("kind"), QStringLiteral("login-password"),
			QStringLiteral("user"), user};
}

std::optional<QString> SecretToolStore::get(const QString &user)
{
	QProcess p;
	p.start(m_tool, QStringList{QStringLiteral("lookup")} + attributes(user));
	if (!p.waitForStarted(kTimeoutMs) || !p.waitForFinished(kTimeoutMs)) {
		p.kill();
		p.waitForFinished(1000);
		qCWarning(lcAgent) << "reading the Secret Service failed (secret-tool did not finish)";
		return std::nullopt;
	}
	QByteArray out = p.readAllStandardOutput();
	if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 || out.isEmpty())
		return std::nullopt;
	QString pw = QString::fromUtf8(out);
	out.fill('\0');
	return pw;
}

bool SecretToolStore::store(const QString &user, const QString &password)
{
	QProcess p;
	const QString label = QStringLiteral("hx-polkit-agent: %1 的系统授权密码").arg(user);
	p.start(m_tool, QStringList{QStringLiteral("store"), QStringLiteral("--label=") + label} +
						attributes(user));
	if (!p.waitForStarted(kTimeoutMs)) {
		qCWarning(lcAgent) << "writing the Secret Service failed (secret-tool did not start)";
		return false;
	}
	QByteArray data = password.toUtf8();
	p.write(data);
	data.fill('\0');
	p.closeWriteChannel();
	if (!p.waitForFinished(kTimeoutMs)) {
		p.kill();
		p.waitForFinished(1000);
		qCWarning(lcAgent) << "writing the Secret Service timed out";
		return false;
	}
	if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
		qCWarning(lcAgent) << "writing the Secret Service failed, exit code" << p.exitCode();
		return false;
	}
	qCInfo(lcAgent).noquote() << "saved the authorization password of" << user << "in the Secret Service";
	return true;
}

void SecretToolStore::clear(const QString &user)
{
	QProcess p;
	p.start(m_tool, QStringList{QStringLiteral("clear")} + attributes(user));
	if (p.waitForStarted(kTimeoutMs) && p.waitForFinished(kTimeoutMs))
		qCInfo(lcAgent).noquote() << "deleted the authorization password of" << user
								  << "from the Secret Service";
	else
		qCWarning(lcAgent) << "deleting the saved password failed";
}

} // namespace ag
