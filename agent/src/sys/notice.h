// systemd readiness and the once-a-day desktop notification that the agent is running
#pragma once

#include <QString>

namespace ag {

bool sdNotify(const QString &state);
// sends at most one notification per calendar day; state in $XDG_STATE_HOME/hx-archguard/notice
void dailyStartNotice(const QString &summary, const QString &body);

} // namespace ag
