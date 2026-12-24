#include "app/mock_feed.h"

#include "core/approvals.h"
#include "core/controller.h"
#include "core/log.h"
#include "core/mock_guard.h"
#include "core/polkit_cards.h"

#include <QDateTime>
#include <QDir>
#include <QTimer>
#include <unistd.h>

namespace ag {
namespace {

AuthRequest request(const QString &action, const QString &message, const QString &cookie,
					const QString &program = {}, const QString &cmdline = {})
{
	AuthRequest r;
	r.actionId = action;
	r.message = message;
	r.cookie = cookie;
	if (!program.isEmpty()) {
		r.details.insert(QStringLiteral("program"), program);
		r.details.insert(QStringLiteral("command_line"), cmdline);
		r.details.insert(QStringLiteral("user"), QStringLiteral("root"));
	}
	const QString me = qEnvironmentVariable("USER", QStringLiteral("hx"));
	r.identities << Identity{QStringLiteral("user"), qint64(::getuid()), me};
	return r;
}

quint64 minutesAgo(int m)
{
	return quint64(QDateTime::currentMSecsSinceEpoch() - qint64(m) * 60000) * 1000;
}

} // namespace

void seedMockGuard(MockGuardBackend &g)
{
	g.mode = QStringLiteral("enforce");
	g.target = QDir::homePath();
	g.rules = {{QStringLiteral("r1"), QStringLiteral("*"), QStringLiteral("Downloads"), QStringLiteral("allow")},
			   {QStringLiteral("r2"), QStringLiteral("/usr/bin/code"), QStringLiteral(".vscode*"),
				QStringLiteral("allow")},
			   {QStringLiteral("r3"), QStringLiteral("/opt/wechat/wechat"), QStringLiteral("*"),
				QStringLiteral("deny")}};
	g.attempt(QStringLiteral("/usr/bin/code"), QStringLiteral("code"), QStringLiteral("mkdir"),
			  QStringLiteral(".vscode-oss"), minutesAgo(42));
	g.attempt(QStringLiteral("/opt/wechat/wechat"), QStringLiteral("wechat"), QStringLiteral("mkdir"),
			  QStringLiteral("xwechat_files"), minutesAgo(31));
	g.attempt(QStringLiteral("/usr/bin/firefox"), QStringLiteral("firefox"), QStringLiteral("create"),
			  QStringLiteral("Downloads"), minutesAgo(18));
	g.attempt(QStringLiteral("/usr/bin/python3"), QStringLiteral("python3"), QStringLiteral("create"),
			  QStringLiteral(".python_history"), minutesAgo(5));
}

void seedMockApprovals(ApprovalStore &a)
{
	if (!a.list().isEmpty())
		return;
	a.add(request(QStringLiteral("org.freedesktop.NetworkManager.wifi.scan"), {}, QStringLiteral("s1")));
	a.add(request(QStringLiteral("org.freedesktop.policykit.exec"), {}, QStringLiteral("s2"),
				  QStringLiteral("/usr/bin/setcap"),
				  QStringLiteral("/usr/bin/setcap cap_net_admin+ep ") + QDir::homePath() +
					  QStringLiteral("/.local/share/hx-pxy/bin/mihomo")));
	AuthRequest discover = request(QStringLiteral("org.freedesktop.login1.reboot"), {}, QStringLiteral("s3"));
	discover.details.insert(QStringLiteral("caller"), QStringLiteral("/usr/bin/plasmashell"));
	a.add(discover);
}

void feedMock(Controller &ctl, PolkitCards &polkit, MockGuardBackend &guard, bool staggered)
{
	const QList<AuthRequest> reqs{
		request(QStringLiteral("org.freedesktop.policykit.exec"), QStringLiteral("以 root 运行 setcap"),
				QStringLiteral("m1"), QStringLiteral("/usr/bin/setcap"),
				QStringLiteral("/usr/bin/setcap cap_net_admin+ep ") + QDir::homePath() +
					QStringLiteral("/.local/share/demo/bin/tool")),
		request(QStringLiteral("org.freedesktop.NetworkManager.settings.modify.own"),
				QStringLiteral("修改个人网络连接"), QStringLiteral("m2")),
		request(QStringLiteral("org.freedesktop.packagekit.package-install"), QStringLiteral("安装软件包"),
				QStringLiteral("m3")),
	};
	auto log = [](const QString &r) { qCInfo(lcAgent).noquote() << "mock result:" << r; };
	int delay = 0;
	for (const AuthRequest &r : reqs) {
		QTimer::singleShot(staggered ? (delay += 1200) : 0, &polkit, [&ctl, r, log] { ctl.begin(r, log); });
	}
	// the second request was allowed and now waits for its password
	QTimer::singleShot(staggered ? delay + 600 : 0, &polkit,
					   [&polkit, pid = reqs.at(1).shortId()] { polkit.act(pid, kAllow); });
	QTimer::singleShot(staggered ? delay + 1500 : 0, &guard, [&guard] {
		guard.attempt(QStringLiteral("/usr/lib/firefox/firefox"), QStringLiteral("firefox"),
					  QStringLiteral("mkdir"), QStringLiteral(".mozilla-tmp-4f2a9c"));
	});
}

} // namespace ag
