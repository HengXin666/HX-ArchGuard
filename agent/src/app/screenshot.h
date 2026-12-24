// --mock --screenshot-dir D: grabs the card stack and every management page in dark and light, then quits
#pragma once

#include <QObject>
#include <QStringList>

class QQuickWindow;

namespace ag {

class ScreenshotRunner : public QObject {
	Q_OBJECT
public:
	ScreenshotRunner(QQuickWindow *cards, QQuickWindow *manage, QObject *root, QString dir,
					 QObject *parent = nullptr);
	void start();
	static QStringList pages();

private:
	void next();
	void grab();

	QQuickWindow *m_cards;
	QQuickWindow *m_manage;
	QObject *m_root;
	QString m_dir;
	QStringList m_shots;
	QStringList m_themes{QStringLiteral("dark"), QStringLiteral("light")};
	int m_theme = 0, m_shot = -1;
};

} // namespace ag
