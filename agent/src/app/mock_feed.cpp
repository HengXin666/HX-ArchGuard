#include "app/mock_feed.h"

#include "core/approvals.h"
#include "core/controller.h"
#include "core/log.h"
#include "core/mock_guard.h"
#include "core/polkit_cards.h"
#include "core/requester.h"

#include <QDateTime>
#include <QDir>
#include <QTimer>
#include <QUrl>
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

QString demoIcon(const QString &name)
{
	static AppIndex apps(AppDirs::fromEnvironment());
	const QString f = apps.iconFile(name);
	return f.isEmpty() ? QString() : QUrl::fromLocalFile(f).toString();
}

QVariantMap link(const QString &label, int pid, const QString &cmd, const QString &cwd = {})
{
	QVariantMap m{{QStringLiteral("label"), label}, {QStringLiteral("cmd"), cmd}};
	if (pid)
		m.insert(QStringLiteral("pid"), pid);
	if (!cwd.isEmpty())
		m.insert(QStringLiteral("cwd"), cwd);
	return m;
}

quint64 minutesAgo(int m)
{
	return quint64(QDateTime::currentMSecsSinceEpoch() - qint64(m) * 60000) * 1000;
}

} // namespace

QVariantMap mockWho(const QString &cookie)
{
	const QString code = QDir::homePath() + QStringLiteral("/Loli/code/hx-pxy");
	if (cookie == QLatin1String("m1")) // an agent deep in a terminal: the long chain
		return {{QStringLiteral("kind"), QStringLiteral("agent")},
				{QStringLiteral("name"), QStringLiteral("hxoa")},
				{QStringLiteral("process"), QStringLiteral("hxoa")},
				{QStringLiteral("pid"), 48213},
				{QStringLiteral("chain"), QStringLiteral("终端 Konsole › zsh › … › pkexec › setcap")},
				{QStringLiteral("nodes"),
				 QVariantList{link(QStringLiteral("终端 Konsole"), 2210, QStringLiteral("/usr/bin/konsole")),
							  link(QStringLiteral("zsh"), 2236, QStringLiteral("/bin/zsh"), code),
							  link(QStringLiteral("tmux: server"), 2301, QStringLiteral("tmux new -s agents")),
							  link(QStringLiteral("zsh"), 2302, QStringLiteral("-zsh"), code),
							  link(QStringLiteral("hxoa"), 48213, QStringLiteral("hxoa exec 'make install-caps'"), code),
							  link(QStringLiteral("make"), 48240, QStringLiteral("make install-caps"), code),
							  link(QStringLiteral("sh"), 48244, QStringLiteral("/bin/sh -c 'pkexec setcap …'"), code),
							  link(QStringLiteral("pkexec"), 48245, QStringLiteral("pkexec /usr/bin/setcap …"), code),
							  link(QStringLiteral("setcap"), 0, QStringLiteral("/usr/bin/setcap cap_net_admin+ep …"))}}};
	if (cookie == QLatin1String("m2")) // a desktop app with a Chinese name
		return {{QStringLiteral("kind"), QStringLiteral("app")},
				{QStringLiteral("name"), QStringLiteral("系统设置")},
				{QStringLiteral("icon"), demoIcon(QStringLiteral("hxag-demo-settings"))},
				{QStringLiteral("process"), QStringLiteral("systemsettings")},
				{QStringLiteral("pid"), 3120},
				{QStringLiteral("id"), QStringLiteral("systemsettings")}};
	if (cookie == QLatin1String("m3")) // an AppImage: the name is its own claim
		return {{QStringLiteral("kind"), QStringLiteral("app")},
				{QStringLiteral("name"), QStringLiteral("星火应用商店")},
				{QStringLiteral("icon"), demoIcon(QStringLiteral("hxag-demo-store"))},
				{QStringLiteral("process"), QStringLiteral("spark-store")},
				{QStringLiteral("pid"), 5531},
				{QStringLiteral("id"), QStringLiteral("spark-store_4.5.0_x86_64.AppImage")},
				{QStringLiteral("unverified"), true},
				{QStringLiteral("trustNote"), QStringLiteral("AppImage, 名字由它自己声明")},
				{QStringLiteral("chain"), QStringLiteral("星火应用商店 › pkcon")},
				{QStringLiteral("nodes"),
				 QVariantList{link(QStringLiteral("星火应用商店"), 5531,
								   QStringLiteral("/tmp/.mount_sparkQx81/usr/bin/spark-store")),
							  link(QStringLiteral("pkcon"), 5590, QStringLiteral("pkcon install fcitx5-rime"))}}};
	return {};
}

QVariantMap mockWriter(const HomeEvent &e)
{
	if (e.comm == QLatin1String("firefox"))
		return {{QStringLiteral("kind"), QStringLiteral("app")},
				{QStringLiteral("name"), QStringLiteral("Firefox 网络浏览器")},
				{QStringLiteral("icon"), demoIcon(QStringLiteral("hxag-demo-browser"))},
				{QStringLiteral("process"), e.comm},
				{QStringLiteral("pid"), qint64(e.pid)},
				{QStringLiteral("id"), QStringLiteral("firefox")}};
	return {{QStringLiteral("process"), e.comm}, {QStringLiteral("pid"), qint64(e.pid)}};
}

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
	QList<AuthRequest> withWho = reqs;
	for (AuthRequest &r : withWho)
		r.who = mockWho(r.cookie);
	int delay = 0;
	for (const AuthRequest &r : withWho) {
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
