#include "ui/side_window.h"

#include "core/log.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>

#ifdef HXAG_LAYER_SHELL
#include <LayerShellQt/Window>
#endif

namespace ag {
namespace {

constexpr int kMargin = 12;

void keepInCorner(QQuickWindow *w)
{
	auto place = [w] {
		QScreen *s = w->screen() ? w->screen() : QGuiApplication::primaryScreen();
		if (!s)
			return;
		const QRect g = s->availableGeometry();
		w->setPosition(g.right() - w->width() - kMargin + 1, g.bottom() - w->height() - kMargin + 1);
	};
	QObject::connect(w, &QWindow::heightChanged, w, place);
	QObject::connect(w, &QWindow::widthChanged, w, place);
	QObject::connect(w, &QWindow::visibleChanged, w, place);
	place();
}

} // namespace

bool setupSideWindow(QQuickWindow *w)
{
#ifdef HXAG_LAYER_SHELL
	if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
		if (auto *ls = LayerShellQt::Window::get(w)) {
			ls->setLayer(LayerShellQt::Window::LayerTop);
			ls->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorBottom |
														 LayerShellQt::Window::AnchorRight));
			ls->setMargins(QMargins(0, 0, kMargin, kMargin));
			ls->setExclusiveZone(0);
			ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
			ls->setActivateOnShow(false);
			ls->setScope(QStringLiteral("hx-archguard-cards"));
			qCInfo(lcAgent) << "cards use layer-shell";
			return true;
		}
	}
#endif
	w->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
	keepInCorner(w);
	qCInfo(lcAgent) << "cards use a frameless tool window";
	return false;
}

} // namespace ag
