// Demo data for --mock and the screenshots: polkit requests, a password prompt, home-guard events
#pragma once

#include <QString>
#include <QVariantMap>

namespace ag {

class ApprovalStore;
class Controller;
class MockGuardBackend;
class PolkitCards;
struct HomeEvent;

inline const QString kMockPassword = QStringLiteral("dryrun");

void seedMockGuard(MockGuardBackend &guard);
void seedMockApprovals(ApprovalStore &approvals);
// staggered: requests arrive one by one like the real thing; otherwise all at once (screenshots)
// who asked, for the demo requests and home events (core/requester's map shape); icons from the
// demo icons scripts/agent-shots.sh puts on XDG_DATA_DIRS
QVariantMap mockWho(const QString &cookie);
QVariantMap mockWriter(const HomeEvent &e);
void feedMock(Controller &ctl, PolkitCards &polkit, MockGuardBackend &guard, bool staggered);

} // namespace ag
