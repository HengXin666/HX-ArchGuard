#include "ui/app_state.h"

#include <QDateTime>
#include <QFileInfo>
#include <QSettings>

namespace ag {
namespace {

QString when(double t)
{
	if (t <= 0)
		return QStringLiteral("-");
	return QDateTime::fromMSecsSinceEpoch(qint64(t * 1000)).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

} // namespace

AppState::AppState(Options o, ApprovalStore *approvals, PolkitCards *polkit, HomeGuard *guard, QObject *parent)
	: QObject(parent), m_opt(std::move(o)), m_approvals(approvals), m_polkit(polkit), m_guard(guard)
{
	m_theme = m_opt.theme;
	if (m_theme.isEmpty() && !m_opt.screenshot)
		m_theme = QSettings().value(QStringLiteral("ui/theme"), QStringLiteral("system")).toString();
	if (m_theme.isEmpty())
		m_theme = QStringLiteral("system");
	connect(m_polkit, &PolkitCards::pendingChanged, this, &AppState::pendingChanged);
	connect(m_guard, &HomeGuard::pendingChanged, this, &AppState::pendingChanged);
}

void AppState::setThemeMode(const QString &m)
{
	if (m == m_theme)
		return;
	m_theme = m;
	if (!m_opt.screenshot)
		QSettings().setValue(QStringLiteral("ui/theme"), m);
	emit themeModeChanged();
}

QString AppState::version() const
{
#ifdef HXAG_VERSION
	return QStringLiteral(HXAG_VERSION);
#else
	return QString();
#endif
}

void AppState::setPolkitStatus(const QString &s)
{
	if (s == m_polkitStatus)
		return;
	m_polkitStatus = s;
	emit polkitStatusChanged();
}

QVariantList AppState::approvals() const
{
	QVariantList out;
	for (const Approval &a : m_approvals->list()) {
		out << QVariantMap{{QStringLiteral("id"), a.id},
						   {QStringLiteral("action"), a.action},
						   {QStringLiteral("program"), a.program.isEmpty() ? QStringLiteral("-") : a.program},
						   {QStringLiteral("programName"),
							a.program.isEmpty() ? QStringLiteral("-") : QFileInfo(a.program).fileName()},
						   {QStringLiteral("cmd"), a.cmdlineSha256.isEmpty() ? QStringLiteral("-") : a.cmdlineSha256.left(12)},
						   {QStringLiteral("created"), when(a.created)},
						   {QStringLiteral("lastUsed"), when(a.lastUsed)},
						   {QStringLiteral("uses"), a.uses}};
	}
	return out;
}

QVariantList AppState::pending() const
{
	return m_polkit->pending() + m_guard->pending();
}

void AppState::reloadApprovals()
{
	m_approvals->reload();
	emit approvalsChanged();
}

void AppState::revokeApproval(const QString &id)
{
	m_approvals->reload();
	m_approvals->revoke(id);
	emit approvalsChanged();
}

void AppState::clearApprovals()
{
	m_approvals->reload();
	m_approvals->clear();
	emit approvalsChanged();
}

void AppState::openManage(const QString &page)
{
	emit manageRequested(page);
}

} // namespace ag
