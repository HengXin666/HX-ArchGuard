#include <gio/gio.h> // before Qt: GDBusInterfaceInfo has a member named signals

#include "sys/cancel_tap.h"

#include <QMutex>
#include <utility>

namespace ag {

// shared with the GDBus worker thread, which may still run the filter after it is removed
struct CancelTap::State {
	QByteArray path;
	QMutex mutex;
	QStringList cookies;
	GDBusConnection *bus = nullptr;
	guint filterId = 0;
};

namespace {

constexpr char kAgentInterface[] = "org.freedesktop.PolicyKit1.AuthenticationAgent";

GDBusMessage *filter(GDBusConnection *, GDBusMessage *msg, gboolean incoming, gpointer data)
{
	auto *state = static_cast<std::shared_ptr<CancelTap::State> *>(data)->get();
	if (!incoming || g_dbus_message_get_message_type(msg) != G_DBUS_MESSAGE_TYPE_METHOD_CALL)
		return msg;
	if (g_strcmp0(g_dbus_message_get_member(msg), "CancelAuthentication") != 0 ||
		g_strcmp0(g_dbus_message_get_interface(msg), kAgentInterface) != 0 ||
		g_strcmp0(g_dbus_message_get_path(msg), state->path.constData()) != 0)
		return msg;
	GVariant *body = g_dbus_message_get_body(msg);
	if (!body || !g_variant_is_of_type(body, G_VARIANT_TYPE("(s)")))
		return msg;
	const char *cookie = nullptr;
	g_variant_get(body, "(&s)", &cookie);
	QMutexLocker lock(&state->mutex);
	state->cookies << QString::fromUtf8(cookie);
	return msg;
}

void freeState(gpointer data)
{
	delete static_cast<std::shared_ptr<CancelTap::State> *>(data);
}

} // namespace

CancelTap::CancelTap() : m_state(std::make_shared<State>())
{
}

CancelTap::~CancelTap()
{
	if (m_state->bus) {
		g_dbus_connection_remove_filter(m_state->bus, m_state->filterId);
		g_object_unref(m_state->bus);
	}
}

bool CancelTap::install(const QString &objectPath, QString *error)
{
	if (m_state->bus)
		return true;
	GError *err = nullptr;
	// the same singleton polkit_agent_listener_register() exports the agent object on
	GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
	if (!bus) {
		if (error)
			*error = QString::fromUtf8(err->message);
		g_error_free(err);
		return false;
	}
	m_state->path = objectPath.toUtf8();
	m_state->bus = bus;
	m_state->filterId =
		g_dbus_connection_add_filter(bus, filter, new std::shared_ptr<State>(m_state), freeState);
	return true;
}

QStringList CancelTap::take()
{
	QMutexLocker lock(&m_state->mutex);
	return std::exchange(m_state->cookies, {});
}

} // namespace ag
