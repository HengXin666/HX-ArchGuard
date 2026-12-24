#include "ui/tray.h"

#include "core/card_model.h"
#include "core/home_guard.h"
#include "core/polkit_cards.h"
#include "ui/app_state.h"

#include <QApplication>
#include <QMenu>
#include <QStyle>
#include <QSystemTrayIcon>

namespace ag {
namespace {

QString shortText(const QString &s, int n = 48)
{
	return s.size() <= n ? s : s.left(n - 1) + u'…';
}

QIcon themed(const char *name, QStyle::StandardPixmap fallback)
{
	return QIcon::fromTheme(QString::fromLatin1(name), QApplication::style()->standardIcon(fallback));
}

} // namespace

Tray::Tray(AppState *app, PolkitCards *polkit, HomeGuard *guard, CardModel *cards, QObject *parent)
	: QObject(parent), m_app(app), m_polkit(polkit), m_guard(guard), m_cards(cards),
	  m_icon(new QSystemTrayIcon(this)), m_menu(new QMenu)
{
	m_icon->setContextMenu(m_menu);
	connect(m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
		if (r == QSystemTrayIcon::Trigger)
			m_app->openManage(m_app->pending().isEmpty() ? QStringLiteral("guard") : QStringLiteral("pending"));
	});
	connect(m_app, &AppState::pendingChanged, this, &Tray::rebuild);
	connect(m_app, &AppState::approvalsChanged, this, &Tray::rebuild);
	connect(m_guard, &HomeGuard::stateChanged, this, &Tray::rebuild);
	rebuild();
	m_icon->show();
}

Tray::~Tray()
{
	delete m_menu;
}

void Tray::rebuild()
{
	m_menu->clear();
	const QVariantList pending = m_app->pending();
	if (pending.isEmpty())
		m_menu->addAction(QStringLiteral("没有待处理的请求"))->setEnabled(false);
	for (const QVariant &v : pending) {
		const QVariantMap p = v.toMap();
		const bool home = p.value(QStringLiteral("source")).toString() == QLatin1String("home");
		const QString title = (p.value(QStringLiteral("high")).toBool() ? QStringLiteral("⚠ ") : QString()) +
							  shortText(p.value(QStringLiteral("title")).toString());
		QMenu *sub = m_menu->addMenu(home ? QStringLiteral("主目录: ") + title : title);
		if (home) {
			const int cid = p.value(QStringLiteral("cid")).toInt();
			sub->addAction(QStringLiteral("显示卡片"), this, [this, cid] { m_guard->reshow(cid); });
			sub->addAction(QStringLiteral("拒绝"), this, [this, cid] { m_guard->decide(cid, QStringLiteral("deny")); });
			continue;
		}
		const QString pid = p.value(QStringLiteral("id")).toString();
		sub->addAction(QStringLiteral("允许"), this, [this, pid] { m_polkit->act(pid, QStringLiteral("allow")); });
		if (p.value(QStringLiteral("canAlways")).toBool())
			sub->addAction(QStringLiteral("总是允许"), this,
						   [this, pid] { m_polkit->act(pid, QStringLiteral("always")); });
		sub->addAction(QStringLiteral("拒绝"), this, [this, pid] { m_polkit->act(pid, QStringLiteral("deny")); });
		sub->addAction(QStringLiteral("重新显示卡片"), this, [this, pid] { m_polkit->reshow(pid); });
	}
	m_menu->addSeparator();
	if (m_cards->count() > m_cards->visibleCount())
		m_menu->addAction(QStringLiteral("显示全部卡片"), m_cards, &CardModel::reshowAll);
	m_menu->addAction(QStringLiteral("管理窗口…"), this, [this] { m_app->openManage(); });
	const QString mode = m_guard->available() ? m_guard->mode() : QStringLiteral("未运行");
	m_menu->addAction(QStringLiteral("主目录守卫: %1 · 记忆授权 %2 条").arg(mode).arg(m_app->approvals().size()))
		->setEnabled(false);
	const int n = int(pending.size());
	m_icon->setToolTip(n ? QStringLiteral("HX ArchGuard: %1 个待处理请求").arg(n) : QStringLiteral("HX ArchGuard"));
	m_icon->setIcon(n ? themed("dialog-password", QStyle::SP_MessageBoxWarning)
					  : themed("security-high", QStyle::SP_MessageBoxInformation));
}

} // namespace ag
