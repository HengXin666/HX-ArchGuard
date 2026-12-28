#include "app/screenshot.h"

#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>

namespace ag {
namespace {
constexpr int kSettleMs = 1200;
}

ScreenshotRunner::ScreenshotRunner(QQuickWindow *cards, QQuickWindow *manage, QObject *root, QString dir,
								   QObject *parent)
	: QObject(parent), m_cards(cards), m_manage(manage), m_root(root), m_dir(std::move(dir))
{
	m_shots = QStringList{QStringLiteral("cards")} + pages() + QStringList{QStringLiteral("chain")};
}

QStringList ScreenshotRunner::pages()
{
	return {QStringLiteral("pending"), QStringLiteral("approvals"), QStringLiteral("rules"),
			QStringLiteral("events"), QStringLiteral("guard")};
}

void ScreenshotRunner::start()
{
	QDir().mkpath(m_dir);
	QTimer::singleShot(kSettleMs, this, &ScreenshotRunner::next); // the mock feed lands first
}

void ScreenshotRunner::next()
{
	if (++m_shot >= m_shots.size()) {
		m_shot = 0;
		++m_theme;
	}
	if (m_theme >= m_themes.size()) {
		QCoreApplication::exit(0);
		return;
	}
	const QString shot = m_shots.at(m_shot);
	QMetaObject::invokeMethod(m_root, "prepareShot", Q_ARG(QVariant, shot), Q_ARG(QVariant, m_themes.at(m_theme)));
	QTimer::singleShot(kSettleMs, this, &ScreenshotRunner::grab);
}

void ScreenshotRunner::grab()
{
	const QString shot = m_shots.at(m_shot);
	QQuickWindow *w = shot == QLatin1String("cards") || shot == QLatin1String("chain") ? m_cards : m_manage;
	const QImage img = w->grabWindow();
	const QString name = QStringLiteral("%1/%2-%3-%4.png")
							 .arg(m_dir, m_themes.at(m_theme))
							 .arg(m_shot + 1, 2, 10, QLatin1Char('0'))
							 .arg(shot);
	if (img.isNull() || !img.save(name))
		std::fprintf(stderr, "screenshot: failed to save %s\n", qPrintable(name));
	else
		std::printf("%s\n", qPrintable(name));
	std::fflush(stdout);
	next();
}

} // namespace ag
