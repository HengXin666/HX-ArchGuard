#include "core/request.h"

#include "core/shlex.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QRegularExpression>

namespace ag {

QString Identity::label() const
{
	if (kind == QLatin1String("user"))
		return name.isEmpty() ? QStringLiteral("uid %1").arg(uid) : name;
	return kind + u':' + name;
}

QStringList AuthRequest::argv() const
{
	const QString cmd = commandLine();
	if (cmd.isEmpty())
		return program().isEmpty() ? QStringList{} : QStringList{program()};
	if (auto split = shlexSplit(cmd))
		return *split;
	return cmd.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

MatchKey AuthRequest::matchKey() const
{
	if (program().isEmpty())
		return {actionId, caller(), QString()};
	return {actionId, program(), cmdlineHash(commandLine(), targetUser())};
}

QString AuthRequest::shortId() const
{
	return QString::fromLatin1(
			   QCryptographicHash::hash(cookie.toUtf8(), QCryptographicHash::Sha256).toHex())
		.left(8);
}

QString AuthRequest::logRepr() const
{
	const QString prog = program().isEmpty() ? QStringLiteral("-") : QFileInfo(program()).fileName();
	const QString h =
		commandLine().isEmpty() ? QStringLiteral("-") : cmdlineHash(commandLine(), targetUser()).left(12);
	return QStringLiteral("req=%1 action=%2 program=%3 cmd#=%4").arg(shortId(), actionId, prog, h);
}

QString cmdlineHash(const QString &cmdline, const QString &targetUser)
{
	QByteArray data = cmdline.toUtf8();
	data += QByteArray("\0user=", 6);
	data += targetUser.toUtf8();
	return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

std::optional<Identity> pickIdentity(const QList<Identity> &ids, qint64 myUid)
{
	std::optional<Identity> first;
	for (const Identity &i : ids) {
		if (i.kind != QLatin1String("user"))
			continue;
		if (i.uid == myUid)
			return i;
		if (!first)
			first = i;
	}
	return first;
}

} // namespace ag
