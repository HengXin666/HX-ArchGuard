// Shared test fixtures: requests like the Python conftest's make_req
#pragma once

#include "core/request.h"

#include <QString>

constexpr qint64 kUid = 1000;
inline const QString kHome = QStringLiteral("/home/hx");
inline const QString kPk = QStringLiteral("org.freedesktop.policykit.exec");

inline ag::AuthRequest makeReq(const QString &action = QStringLiteral("org.example.do"),
							   const QString &program = {}, const QString &cmdline = {}, qint64 uid = kUid,
							   const QString &cookie = QStringLiteral("c1"), const QString &user = {})
{
	ag::AuthRequest r;
	r.actionId = action;
	r.message = QStringLiteral("msg ") + action;
	r.cookie = cookie;
	if (!program.isEmpty()) {
		r.details.insert(QStringLiteral("program"), program);
		r.details.insert(QStringLiteral("command_line"), cmdline.isEmpty() ? program : cmdline);
	}
	if (!user.isEmpty())
		r.details.insert(QStringLiteral("user"), user);
	const QString name =
		uid == kUid ? QStringLiteral("hx") : (uid == 0 ? QStringLiteral("root") : QString::number(uid));
	r.identities << ag::Identity{QStringLiteral("user"), uid, name};
	return r;
}
