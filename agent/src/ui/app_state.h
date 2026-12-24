// What QML and the tray read: theme, remembered approvals, the pending list across polkit and the guard
#pragma once

#include "core/approvals.h"
#include "core/home_guard.h"
#include "core/polkit_cards.h"

#include <QObject>
#include <QVariantList>

namespace ag {

class AppState : public QObject {
	Q_OBJECT
	Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
	Q_PROPERTY(bool reducedMotion READ reducedMotion CONSTANT)
	Q_PROPERTY(bool screenshotMode READ screenshotMode CONSTANT)
	Q_PROPERTY(bool mock READ mock CONSTANT)
	Q_PROPERTY(QString version READ version CONSTANT)
	Q_PROPERTY(QString polkitStatus READ polkitStatus NOTIFY polkitStatusChanged)
	Q_PROPERTY(QVariantList approvals READ approvals NOTIFY approvalsChanged)
	Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
public:
	struct Options {
		bool screenshot = false;
		bool mock = false;
		bool reducedMotion = false;
		QString theme; // empty: the saved choice
	};
	AppState(Options o, ApprovalStore *approvals, PolkitCards *polkit, HomeGuard *guard,
			 QObject *parent = nullptr);

	QString themeMode() const
	{
		return m_theme;
	}
	void setThemeMode(const QString &m);
	bool reducedMotion() const
	{
		return m_opt.reducedMotion;
	}
	bool screenshotMode() const
	{
		return m_opt.screenshot;
	}
	bool mock() const
	{
		return m_opt.mock;
	}
	QString version() const;
	QString polkitStatus() const
	{
		return m_polkitStatus;
	}
	void setPolkitStatus(const QString &s);
	QVariantList approvals() const;
	QVariantList pending() const;

	Q_INVOKABLE void reloadApprovals();
	Q_INVOKABLE void revokeApproval(const QString &id);
	Q_INVOKABLE void clearApprovals();
	Q_INVOKABLE void openManage(const QString &page = QStringLiteral("pending"));

signals:
	void themeModeChanged();
	void polkitStatusChanged();
	void approvalsChanged();
	void pendingChanged();
	void manageRequested(const QString &page);

private:
	Options m_opt;
	ApprovalStore *m_approvals;
	PolkitCards *m_polkit;
	HomeGuard *m_guard;
	QString m_theme;
	QString m_polkitStatus;
};

} // namespace ag
