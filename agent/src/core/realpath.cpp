#include "core/realpath.h"

#include <QFile>
#include <QStringList>
#include <sys/stat.h>
#include <unistd.h>

namespace ag {
namespace {

// posixpath._joinrealpath; depth guards against symlink loops
QString join(QString resolved, const QString &rest, int depth)
{
	if (depth > 40)
		return resolved + u'/' + rest;
	const QStringList parts = rest.split(u'/');
	for (int i = 0; i < parts.size(); ++i) {
		const QString &name = parts.at(i);
		if (name.isEmpty() || name == QLatin1String("."))
			continue;
		if (name == QLatin1String("..")) {
			const int cut = resolved.lastIndexOf(u'/');
			resolved = cut <= 0 ? QString() : resolved.left(cut);
			continue;
		}
		const QString next = resolved + u'/' + name;
		struct stat st{};
		if (::lstat(QFile::encodeName(next).constData(), &st) != 0 || !S_ISLNK(st.st_mode)) {
			resolved = next;
			continue;
		}
		char buf[4096];
		const ssize_t n = ::readlink(QFile::encodeName(next).constData(), buf, sizeof(buf) - 1);
		if (n < 0) {
			resolved = next;
			continue;
		}
		const QString link = QFile::decodeName(QByteArray(buf, int(n)));
		resolved = join(link.startsWith(u'/') ? QString() : resolved, link, depth + 1);
	}
	return resolved;
}

} // namespace

QString lenientRealpath(const QString &path)
{
	const QString r = join(QString(), path, 0);
	return r.isEmpty() ? QStringLiteral("/") : r;
}

} // namespace ag
