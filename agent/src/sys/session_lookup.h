// Which logind session to register for: XDG_SESSION_ID, else the user's graphical Display session
#pragma once

#include <QString>

namespace ag {

// empty and *error when nothing fits
QString findGraphicalSession(uint uid, QString *error);
// logind: the session is local (not remote) and active (in the foreground on its seat)
bool sessionIsActiveLocal(const QString &sid);

} // namespace ag
