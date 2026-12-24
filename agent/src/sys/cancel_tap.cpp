#include "sys/cancel_tap.h"

namespace ag {

struct CancelTap::State {};

CancelTap::CancelTap() = default;
CancelTap::~CancelTap() = default;

bool CancelTap::install(const QString &, QString *)
{
	return true;
}

QStringList CancelTap::take()
{
	return {};
}

} // namespace ag
