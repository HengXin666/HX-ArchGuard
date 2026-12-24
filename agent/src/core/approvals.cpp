#include "core/approvals.h"

#include "core/log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ag {
namespace {

constexpr int kVersion = 1;

bool writeAll(int fd, const QByteArray &data)
{
	qsizetype off = 0;
	while (off < data.size()) {
		const ssize_t n = ::write(fd, data.constData() + off, size_t(data.size() - off));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return false;
		}
		off += n;
	}
	return true;
}

QString randomId()
{
	return QString::number(QRandomGenerator::system()->generate(), 16).rightJustified(8, u'0');
}

} // namespace

QString defaultConfigDir()
{
	QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
	if (base.isEmpty())
		base = QDir::homePath() + QStringLiteral("/.config");
	return base + QStringLiteral("/hx-polkit-agent");
}

ApprovalStore::ApprovalStore(QString path, Clock clock) : m_path(std::move(path)), m_clock(std::move(clock))
{
	if (!m_clock)
		m_clock = [] { return QDateTime::currentMSecsSinceEpoch() / 1000.0; };
	reload();
}

void ApprovalStore::reload()
{
	m_items.clear();
	QFile f(m_path);
	if (!f.exists())
		return;
	if (!f.open(QIODevice::ReadOnly)) {
		qCWarning(lcAgent) << "approvals file unreadable, ignored this time:" << f.errorString();
		return;
	}
	QJsonParseError err{};
	const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		qCWarning(lcAgent) << "approvals file is not valid JSON, ignored this time";
		return;
	}
	for (const QJsonValue &v : doc.object().value(QStringLiteral("approvals")).toArray()) {
		const QJsonObject o = v.toObject();
		Approval a;
		a.id = o.value(QStringLiteral("id")).toString();
		a.action = o.value(QStringLiteral("action")).toString();
		a.program = o.value(QStringLiteral("program")).toString();
		a.cmdlineSha256 = o.value(QStringLiteral("cmdline_sha256")).toString();
		a.created = o.value(QStringLiteral("created")).toDouble();
		a.lastUsed = o.value(QStringLiteral("last_used")).toDouble();
		a.uses = o.value(QStringLiteral("uses")).toInt();
		if (a.id.isEmpty() || a.action.isEmpty()) {
			qCWarning(lcAgent) << "ignoring a malformed approval entry";
			continue;
		}
		m_items << a;
	}
}

bool ApprovalStore::save()
{
	const QFileInfo fi(m_path);
	QDir().mkpath(fi.absolutePath());
	::chmod(QFile::encodeName(fi.absolutePath()).constData(), 0700);
	QJsonArray arr;
	for (const Approval &a : std::as_const(m_items)) {
		arr.append(QJsonObject{{QStringLiteral("id"), a.id},
							   {QStringLiteral("action"), a.action},
							   {QStringLiteral("program"), a.program},
							   {QStringLiteral("cmdline_sha256"), a.cmdlineSha256},
							   {QStringLiteral("created"), a.created},
							   {QStringLiteral("last_used"), a.lastUsed},
							   {QStringLiteral("uses"), a.uses}});
	}
	const QJsonObject root{{QStringLiteral("version"), kVersion}, {QStringLiteral("approvals"), arr}};
	QByteArray tmpl = QFile::encodeName(fi.absolutePath() + QStringLiteral("/.approvals.XXXXXX"));
	const int fd = ::mkstemp(tmpl.data());
	if (fd < 0) {
		qCWarning(lcAgent) << "cannot write approvals:" << strerror(errno);
		return false;
	}
	const bool ok = ::fchmod(fd, 0600) == 0 &&
					writeAll(fd, QJsonDocument(root).toJson(QJsonDocument::Indented)) &&
					::fsync(fd) == 0;
	::close(fd);
	if (!ok || ::rename(tmpl.constData(), QFile::encodeName(m_path).constData()) != 0) {
		::unlink(tmpl.constData());
		qCWarning(lcAgent) << "cannot write approvals file";
		return false;
	}
	return true;
}

std::optional<Approval> ApprovalStore::find(const AuthRequest &req) const
{
	const MatchKey key = req.matchKey();
	for (const Approval &a : m_items)
		if (a.key() == key)
			return a;
	return std::nullopt;
}

Approval ApprovalStore::add(const AuthRequest &req)
{
	if (auto existing = find(req))
		return *existing;
	const MatchKey k = req.matchKey();
	Approval a{randomId(), k.action, k.program, k.digest, m_clock(), 0, 0};
	m_items << a;
	save();
	return a;
}

void ApprovalStore::touch(const QString &id)
{
	for (Approval &a : m_items) {
		if (a.id == id) {
			a.lastUsed = m_clock();
			++a.uses;
		}
	}
	save();
}

bool ApprovalStore::revoke(const QString &id)
{
	const auto before = m_items.size();
	m_items.removeIf([&](const Approval &a) { return a.id == id; });
	if (m_items.size() == before)
		return false;
	save();
	return true;
}

int ApprovalStore::clear()
{
	const int n = int(m_items.size());
	m_items.clear();
	save();
	return n;
}

} // namespace ag
