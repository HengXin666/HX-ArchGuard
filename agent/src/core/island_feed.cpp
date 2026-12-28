#include "core/island_feed.h"

#include "core/controller_types.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace ag {
namespace {

const QString kPolkit = QStringLiteral("polkit");
const QString kPassword = QStringLiteral("password");
const QString kHome = QStringLiteral("home");
const QString kOpen = QStringLiteral("open");
const QString kIslandExe = QStringLiteral("hx-island");

QJsonObject action(const QString &id, const QString &label, const QString &icon, const QString &style)
{
	return {{QStringLiteral("id"), id},
			{QStringLiteral("label"), label},
			{QStringLiteral("icon"), icon},
			{QStringLiteral("style"), style}};
}

// who asked, short: the app / agent name (core/requester), else its process name
QString whoLabel(const QVariantMap &info)
{
	const QVariantMap who = info.value(QStringLiteral("who")).toMap();
	const QString name = who.value(QStringLiteral("name")).toString();
	return name.isEmpty() ? who.value(QStringLiteral("process")).toString() : name;
}

// "Claude Code · pacman · 需要授权才能运行 …": who asked, the command's program, polkit's message
QString polkitSubtitle(const QVariantMap &info)
{
	const QString command = info.value(QStringLiteral("command")).toString();
	QStringList parts{whoLabel(info), QFileInfo(command.section(u' ', 0, 0)).fileName(),
					  info.value(QStringLiteral("message")).toString()};
	parts.removeAll(QString());
	parts.removeDuplicates();
	return parts.join(QStringLiteral(" · "));
}

QString localId(int cid)
{
	return QStringLiteral("c%1").arg(cid);
}

int cidOf(const QString &localId)
{
	if (!localId.startsWith(u'c'))
		return 0;
	bool ok = false;
	const int cid = localId.mid(1).toInt(&ok);
	return ok && cid > 0 ? cid : 0;
}

} // namespace

QString islandCallerRefusal(const IslandCaller &c, qint64 myUid)
{
	if (myUid < 0 || c.uid != myUid)
		return QStringLiteral("another uid");
	if (c.sender.isEmpty() || c.islandOwner.isEmpty() || c.sender != c.islandOwner)
		return QStringLiteral("not the owner of org.hx.Island1");
	QString exe = c.exe;
	if (exe.endsWith(QLatin1String(" (deleted)"))) // the binary was upgraded under the running island
		exe.chop(10);
	if (QFileInfo(exe).fileName() != kIslandExe)
		return QStringLiteral("not the hx-island executable");
	return {};
}

QString IslandFeed::localIdOf(int cid)
{
	return localId(cid);
}

bool IslandFeed::allowFromIsland(const QString &kind, const QVariantMap &info)
{
	if (kind == kHome)
		return true; // 允许一次: a temporary rule; a change the daemon guards comes back as a
					 // polkit request
	return kind == kPolkit && !info.value(QStringLiteral("high")).toBool() &&
		   info.value(QStringLiteral("ownIdentity")).toBool();
}

// input mode: the request in the card's own words (polkit's message), who asked, the command; a
// password card adds an input field the island submits through Answer
static QJsonObject inputCard(QJsonObject c, const QString &kind, const QVariantMap &info)
{
	const QVariantMap prompt = info.value(QStringLiteral("prompt")).toMap();
	const bool high = info.value(QStringLiteral("high")).toBool() ||
					  prompt.value(QStringLiteral("high")).toBool();
	QString message = info.value(QStringLiteral("message")).toString();
	if (message.isEmpty())
		message = prompt.value(QStringLiteral("message")).toString().simplified();
	const QString command = info.value(QStringLiteral("command")).toString();
	QString who = whoLabel(info);
	if (who.isEmpty())
		who = QFileInfo(info.value(QStringLiteral("requester")).toString()).fileName();
	if (who.isEmpty())
		who = QFileInfo(command.section(u' ', 0, 0)).fileName();
	const QString risk = high ? info.value(QStringLiteral("riskTitle")).toString() : QString();
	QStringList sub;
	for (const QString &part : {who, risk})
		if (!part.isEmpty())
			sub << part;
	c.insert(QStringLiteral("title"),
			 message.isEmpty() ? info.value(QStringLiteral("action")).toString() : message);
	c.insert(QStringLiteral("subtitle"), sub.join(QStringLiteral(" · ")));
	c.insert(QStringLiteral("value"),
			 command.isEmpty() ? info.value(QStringLiteral("action")).toString() : command);
	QJsonArray actions{
		action(kDeny, QStringLiteral("拒绝"), QStringLiteral("x"), QStringLiteral("danger"))};
	if (kind == kPassword) {
		c.insert(QStringLiteral("icon"), QStringLiteral("lock"));
		c.insert(
			QStringLiteral("input"),
			QJsonObject{
				{QStringLiteral("prompt"), prompt.value(QStringLiteral("prompt")).toString()},
				{QStringLiteral("secret"), !prompt.value(QStringLiteral("echo")).toBool()},
				{QStringLiteral("error"), prompt.value(QStringLiteral("error")).toString()},
				{QStringLiteral("identity"), prompt.value(QStringLiteral("identity")).toString()},
				{QStringLiteral("busy"), info.value(QStringLiteral("busy")).toBool()}});
		actions << action(kAllow, QStringLiteral("授权"), QStringLiteral("lock-open"),
						  QStringLiteral("primary"));
	} else {
		c.insert(QStringLiteral("icon"), QStringLiteral("shield"));
		actions << action(kAllow, QStringLiteral("允许"), QStringLiteral("check"),
						  QStringLiteral("primary"));
	}
	c.insert(QStringLiteral("actions"), actions);
	return c;
}

QJsonObject IslandFeed::cardFor(int cid, const QString &kind, const QVariantMap &info,
								qint64 updatedAt, bool input)
{
	if (kind != kPolkit && kind != kPassword && kind != kHome)
		return {};
	const bool high = info.value(QStringLiteral("high")).toBool();
	QJsonObject c{{QStringLiteral("id"), localId(cid)},
				  {QStringLiteral("kind"), QStringLiteral("approval")},
				  {QStringLiteral("active"), true},
				  {QStringLiteral("urgency"), high ? 3 : 2},
				  {QStringLiteral("updatedAt"), updatedAt}};
	// the app, process, ids and chain behind the request, already sanitized (core/requester); an island that
	// does not know the field still names the requester in the subtitle
	const QVariantMap who = info.value(QStringLiteral("who")).toMap();
	if (!who.isEmpty())
		c.insert(QStringLiteral("requester"), QJsonObject::fromVariantMap(who));
	if (input && kind != kHome) {
		if (info.value(QStringLiteral("prompt")).toMap().value(QStringLiteral("high")).toBool())
			c.insert(QStringLiteral("urgency"), 3);
		return inputCard(c, kind, info);
	}
	QJsonArray actions{action(kDeny, QStringLiteral("拒绝"), QStringLiteral("x"), QStringLiteral("danger"))};
	if (kind == kHome) {
		c.insert(QStringLiteral("title"), QStringLiteral("写入主目录根"));
		c.insert(QStringLiteral("subtitle"), info.value(QStringLiteral("sentence")).toString());
		c.insert(QStringLiteral("value"), info.value(QStringLiteral("exe")).toString());
		c.insert(QStringLiteral("icon"), QStringLiteral("folder-plus"));
		actions << action(kAllow, QStringLiteral("允许一次"), QStringLiteral("check"), QStringLiteral("primary"));
		actions << action(kOpen, QStringLiteral("打开"), QStringLiteral("external-link"), QStringLiteral("plain"));
	} else if (kind == kPassword) {
		c.insert(QStringLiteral("title"), info.value(QStringLiteral("title")).toString());
		const QString sub = polkitSubtitle(info);
		c.insert(QStringLiteral("subtitle"), sub.isEmpty() ? QStringLiteral("在 ArchGuard 里输入密码")
														   : QStringLiteral("在 ArchGuard 里输入密码 · ") + sub);
		c.insert(QStringLiteral("icon"), QStringLiteral("lock"));
		actions << action(kOpen, QStringLiteral("输入密码"), QStringLiteral("external-link"),
						  QStringLiteral("primary"));
	} else {
		c.insert(QStringLiteral("title"), info.value(QStringLiteral("title")).toString());
		c.insert(QStringLiteral("subtitle"), polkitSubtitle(info));
		c.insert(QStringLiteral("value"), info.value(QStringLiteral("command")).toString());
		c.insert(QStringLiteral("icon"), QStringLiteral("shield"));
		if (allowFromIsland(kind, info)) {
			actions << action(kAllow, QStringLiteral("允许"), QStringLiteral("check"), QStringLiteral("primary"));
			actions << action(kOpen, QStringLiteral("打开"), QStringLiteral("external-link"), QStringLiteral("plain"));
		} else {
			actions << action(kOpen, QStringLiteral("去 ArchGuard 授权"), QStringLiteral("external-link"),
							  QStringLiteral("primary"));
		}
	}
	c.insert(QStringLiteral("actions"), actions);
	return c;
}

IslandFeed::IslandFeed(CardModel *cards, QObject *parent) : QObject(parent), m_cards(cards)
{
	connect(m_cards, &CardModel::changed, this, &IslandFeed::rebuild);
	rebuild();
}

void IslandFeed::rebuild()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QHash<int, qint64> since;
	QJsonArray out;
	QStringList ids;
	for (int row = 0; row < m_cards->rowCount(); ++row) {
		const QModelIndex i = m_cards->index(row);
		const int cid = i.data(CardModel::CidRole).toInt();
		const qint64 at = m_since.value(cid, now);
		const QJsonObject c = cardFor(cid, i.data(CardModel::KindRole).toString(),
									  i.data(CardModel::InfoRole).toMap(), at, m_input);
		if (c.isEmpty())
			continue;
		since.insert(cid, at);
		ids << localId(cid);
		out << c;
	}
	m_since = since;
	m_ids = ids;
	const QByteArray json = QJsonDocument(out).toJson(QJsonDocument::Compact);
	if (json == m_json)
		return;
	m_json = json;
	emit changed();
}

IslandFeed::Outcome IslandFeed::activate(const QString &localId, const QString &actionId)
{
	const int cid = cidOf(localId);
	if (!cid || !m_cards->contains(cid))
		return Outcome::Ignored;
	const QString kind = m_cards->kind(cid);
	if (kind != kPolkit && kind != kPassword && kind != kHome)
		return Outcome::Ignored;
	if (actionId == kOpen) {
		m_cards->reshow(cid);
		return Outcome::Opened;
	}
	if (actionId == kDeny) {
		m_cards->act(cid, kDeny);
		return Outcome::Done;
	}
	if (actionId != kAllow)
		return Outcome::Ignored;
	if (m_input) {
		if (kind == kPassword)
			return Outcome::Ignored; // the password comes with Answer
		// a password the request still needs turns this card into an input card on the island
		m_cards->act(cid, kind == kHome ? QStringLiteral("once") : kAllow);
		return Outcome::Done;
	}
	// decided on the card as it is now, not as the island last saw it
	if (!allowFromIsland(kind, m_cards->info(cid))) {
		m_cards->reshow(cid);
		return Outcome::Opened;
	}
	m_cards->act(cid, kind == kHome ? QStringLiteral("once") : kAllow);
	if (m_cards->contains(cid) && m_cards->kind(cid) == kPassword) {
		m_cards->reshow(cid); // no saved password: ArchGuard's own card asks for it
		return Outcome::Opened;
	}
	return Outcome::Done;
}

void IslandFeed::setIslandInput(bool on)
{
	if (m_input == on)
		return;
	m_input = on;
	rebuild();
}

IslandFeed::Outcome IslandFeed::answer(const QString &localId, const QString &text)
{
	const int cid = cidOf(localId);
	if (!m_input || !cid || !m_cards->contains(cid) || m_cards->kind(cid) != kPassword)
		return Outcome::Ignored;
	const QVariantMap info = m_cards->info(cid);
	if (info.value(QStringLiteral("busy")).toBool())
		return Outcome::Ignored;
	const QVariantMap prompt = info.value(QStringLiteral("prompt")).toMap();
	// remember like the side card's switch, which is on by default
	m_cards->act(cid, QStringLiteral("submit"),
				 QVariantMap{{QStringLiteral("password"), text},
							 {QStringLiteral("remember"),
							  prompt.value(QStringLiteral("canRemember")).toBool()}});
	return Outcome::Done;
}

} // namespace ag
