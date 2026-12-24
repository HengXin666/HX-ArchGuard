// Which logind session to register for: XDG_SESSION_ID, else the user's graphical Display session
#pragma once

#include <QString>

namespace ag {

// empty and *error when nothing fits
QString findGraphicalSession(uint uid, QString *error);

} // namespace ag
