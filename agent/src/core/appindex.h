// Human names for processes: .desktop entries (Name[zh_CN] before Name), their icons, and the
// Description of systemd --user units. Read from the XDG dirs; display only.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace ag {

struct DesktopApp {
	QString id;		  // org.kde.konsole (the file name without .desktop, subdirs joined with '-')
	QString name;	  // in the session's language when the entry has it
	QString icon;	  // Icon= as written
	QString exec;	  // canonical path of Exec's (or TryExec's) program, empty when not found
	QString wmClass;  // StartupWMClass
	QString flatpak;  // X-Flatpak
	bool terminal = false; // Categories has TerminalEmulator
	bool systemFile = false; // the .desktop file and its directory belong to root
};

struct AppDirs {
	QStringList data;  // XDG data dirs, most important first ($XDG_DATA_HOME, then $XDG_DATA_DIRS)
	QStringList units; // systemd --user unit dirs, most important first
	QString locale;	   // zh_CN
	static AppDirs fromEnvironment();
};

class AppIndex {
public:
	explicit AppIndex(AppDirs dirs);

	const DesktopApp *byId(const QString &id);
	// by the canonical path of the program a desktop entry starts
	const DesktopApp *byExe(const QString &canonicalExe);
	// the only entry whose program, TryExec or StartupWMClass has this basename; nullptr when none or several
	const DesktopApp *byBasename(const QString &basename);
	// an existing .png / .svg for an icon name or absolute path, empty otherwise
	QString iconFile(const QString &icon) const;
	// Description= of a systemd --user unit (foo@bar.service falls back to foo@.service)
	QString unitDescription(const QString &unit) const;
	QString locale() const
	{
		return m_dirs.locale;
	}

private:
	void refresh();
	void load();

	AppDirs m_dirs;
	QList<DesktopApp> m_apps;
	QHash<QString, int> m_byId, m_byExe;
	QHash<QString, QList<int>> m_byBase;
	QList<QDateTime> m_stamps;
	bool m_loaded = false;
};

} // namespace ag
