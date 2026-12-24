// os.path.realpath(strict=False): resolves symlinks of the existing prefix, normalises the rest lexically
#pragma once

#include <QString>

namespace ag {

QString lenientRealpath(const QString &path);

} // namespace ag
