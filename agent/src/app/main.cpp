// hx-archguard-agent: non-modal polkit approvals and home-guard cards for the graphical session
#include "app/agent_app.h"
#include "core/secret_store.h"
#include "sys/session_lookup.h"

#include <HxUi/HxUi.h>
#include <notice/notice_host.h>
#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QQuickStyle>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace {

int g_sigFd[2] = {-1, -1};

void onSignal(int)
{
	const char c = 1;
	[[maybe_unused]] const ssize_t n = ::write(g_sigFd[1], &c, 1);
}

// SIGTERM / SIGINT end the event loop so pending requests are answered and the agent unregisters
void quitOnSignals(QCoreApplication &app)
{
	if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, g_sigFd) != 0)
		return;
	auto *n = new QSocketNotifier(g_sigFd[0], QSocketNotifier::Read, &app);
	QObject::connect(n, &QSocketNotifier::activated, &app, [&app] {
		char c;
		[[maybe_unused]] const ssize_t r = ::read(g_sigFd[0], &c, 1);
		app.quit();
	});
	struct sigaction sa{};
	sa.sa_handler = onSignal;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESTART;
	sigaction(SIGTERM, &sa, nullptr);
	sigaction(SIGINT, &sa, nullptr);
}

int check()
{
	int rc = 0;
	const QString tool = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
	std::printf("secret-tool: %s\n", tool.isEmpty() ? "missing (libsecret)" : qPrintable(tool));
	if (tool.isEmpty())
		rc = 1;
	QString err;
	const QString sid = ag::findGraphicalSession(::getuid(), &err);
	std::printf("session: %s\n", sid.isEmpty() ? qPrintable(QStringLiteral("not found: ") + err) : qPrintable(sid));
	if (sid.isEmpty())
		rc = 1;
	std::printf(hxui::NoticeHost::layerShellBuiltIn() ? "layer-shell: built in (HX-UI-Qt NoticeHost)\n"
													 : "layer-shell: not built in (cards use a tool window)\n");
	return rc;
}

} // namespace

int main(int argc, char *argv[])
{
	QApplication::setApplicationName(QStringLiteral("hx-archguard-agent"));
	QApplication::setOrganizationName(QStringLiteral("hx-archguard"));
	QApplication::setApplicationVersion(QStringLiteral(HXAG_VERSION));
	QApplication::setDesktopFileName(QStringLiteral("hx-archguard-agent"));
	QApplication app(argc, argv);
	app.setQuitOnLastWindowClosed(false);
	app.setApplicationDisplayName(QStringLiteral("HX ArchGuard"));
	// mascot for the manage window and dialogs (Wayland takes it from the desktop file's Icon=hx-archguard); the tray
	// keeps its monochrome theme glyphs, which stay legible at panel size and show the pending state
	app.setWindowIcon(QIcon::fromTheme(QStringLiteral("hx-archguard"), QIcon(QStringLiteral(":/hx-archguard/hx-archguard.png"))));

	QCommandLineParser p;
	p.setApplicationDescription(QStringLiteral("非模态 polkit 审批与主目录审批 (侧边卡片)"));
	p.addHelpOption();
	p.addVersionOption();
	const QCommandLineOption mock(QStringLiteral("mock"), QStringLiteral("演示模式: 不连 polkit 与守护进程, 假密码 dryrun"));
	const QCommandLineOption shots(QStringLiteral("screenshot-dir"),
								   QStringLiteral("(配合 --mock) 截图卡片与管理窗口的亮暗主题后退出"), QStringLiteral("dir"));
	const QCommandLineOption theme(QStringLiteral("theme"), QStringLiteral("system | dark | light"), QStringLiteral("mode"));
	const QCommandLineOption noNotice(QStringLiteral("no-notice"), QStringLiteral("启动时不发每日一次的桌面通知"));
	const QCommandLineOption checkOpt(QStringLiteral("check"), QStringLiteral("检查依赖与图形会话, 不注册"));
	p.addOptions({mock, shots, theme, noNotice, checkOpt});
	p.process(app);
	if (p.isSet(checkOpt))
		return check();
	if (p.isSet(shots) && !p.isSet(mock)) {
		std::fprintf(stderr, "--screenshot-dir needs --mock\n");
		return 2;
	}

	QQuickStyle::setStyle(QStringLiteral("Basic"));
	hxui::init(app);
	// before the first window: the manage window's sidebar vibrancy (frosted / liquid glass) needs an alpha channel
	hxui::prepareTranslucency();
	quitOnSignals(app);

	ag::AgentOptions o;
	o.mock = p.isSet(mock);
	o.screenshotDir = p.value(shots);
	o.theme = p.value(theme);
	o.notice = !p.isSet(noNotice);
	ag::AgentApp agent(o);
	if (const int rc = agent.start(); rc != 0)
		return rc;
	const int rc = app.exec();
	agent.shutdown();
	return rc;
}
