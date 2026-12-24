// Demo data for --mock and the screenshots: polkit requests, a password prompt, home-guard events
#pragma once

#include <QString>

namespace ag {

class ApprovalStore;
class Controller;
class MockGuardBackend;
class PolkitCards;

inline const QString kMockPassword = QStringLiteral("dryrun");

void seedMockGuard(MockGuardBackend &guard);
void seedMockApprovals(ApprovalStore &approvals);
// staggered: requests arrive one by one like the real thing; otherwise all at once (screenshots)
void feedMock(Controller &ctl, PolkitCards &polkit, MockGuardBackend &guard, bool staggered);

} // namespace ag
