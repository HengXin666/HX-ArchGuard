// org.hx.ArchGuard1.Home on D-Bus with polkit authorization for changes
#include "daemon.h"
#include "util.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-journal.h>

typedef int (*hg_do_fn)(struct hg_daemon *d, sd_bus_message *m);

struct pending {
	struct hg_daemon *d;
	sd_bus_message *msg;
	hg_do_fn fn;
};

static int polkit_reply(sd_bus_message *reply, void *userdata, sd_bus_error *ret_error)
{
	struct pending *p = userdata;
	const sd_bus_error *e = sd_bus_message_get_error(reply);
	int authorized = 0, challenge = 0, r;

	if (e) {
		sd_journal_print(LOG_WARNING, "polkit check failed: %s", e->message ? e->message : e->name);
	} else {
		r = sd_bus_message_enter_container(reply, 'r', "bba{ss}");
		if (r >= 0)
			r = sd_bus_message_read(reply, "bb", &authorized, &challenge);
		if (r < 0)
			authorized = 0;
	}
	if (authorized) {
		sd_bus_message_rewind(p->msg, 1);
		r = p->fn(p->d, p->msg);
		if (r < 0)
			sd_bus_reply_method_errnof(p->msg, -r, "operation failed: %m");
	} else {
		sd_bus_reply_method_errorf(p->msg, SD_BUS_ERROR_ACCESS_DENIED,
								   "not authorized for " HG_POLKIT_ACTION);
	}
	sd_bus_message_unref(p->msg);
	free(p);
	return 0;
}

/* Root callers and private test buses skip polkit */
static int authorize(struct hg_daemon *d, sd_bus_message *m, hg_do_fn fn)
{
	sd_bus_creds *creds = NULL;
	uid_t euid = (uid_t)-1;
	int r;

	if (!d->use_polkit)
		return fn(d, m);
	r = sd_bus_query_sender_creds(m, SD_BUS_CREDS_EUID, &creds);
	if (r >= 0)
		r = sd_bus_creds_get_euid(creds, &euid);
	sd_bus_creds_unref(creds);
	if (r >= 0 && euid == 0)
		return fn(d, m);

	struct pending *p = calloc(1, sizeof(*p));
	if (!p)
		return -ENOMEM;
	p->d = d;
	p->msg = sd_bus_message_ref(m);
	p->fn = fn;
	r = sd_bus_call_method_async(d->bus, NULL, "org.freedesktop.PolicyKit1",
								 "/org/freedesktop/PolicyKit1/Authority",
								 "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization",
								 polkit_reply, p, "(sa{sv})sa{ss}us", "system-bus-name", 1, "name",
								 "s", sd_bus_message_get_sender(m), HG_POLKIT_ACTION, 0, 1u, "");
	if (r < 0) {
		sd_bus_message_unref(p->msg);
		free(p);
		return r;
	}
	return 1;
}

static int m_get_mode(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	return sd_bus_reply_method_return(m, "s", hg_mode_str(d->mode));
}

static int m_get_target(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	return sd_bus_reply_method_return(m, "s", d->cfg.target);
}

static int do_set_mode(struct hg_daemon *d, sd_bus_message *m)
{
	const char *s;
	int r = sd_bus_message_read(m, "s", &s);
	if (r < 0)
		return r;
	int mode = hg_mode_parse(s);
	if (mode < 0)
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS,
										  "mode must be off, audit or enforce");
	r = hg_daemon_set_mode(d, mode);
	if (r < 0)
		return r;
	return sd_bus_reply_method_return(m, "");
}

static int m_set_mode(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	return authorize(userdata, m, do_set_mode);
}

static int m_list_rules(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	sd_bus_message *reply = NULL;
	int r = sd_bus_message_new_method_return(m, &reply);
	if (r >= 0)
		r = sd_bus_message_open_container(reply, 'a', "(ssss)");
	for (size_t i = 0; r >= 0 && i < d->rules.n; i++) {
		const struct hg_rule *ru = &d->rules.v[i];
		r = sd_bus_message_append(reply, "(ssss)", ru->id, ru->exe, ru->pattern,
								  hg_decision_str(ru->decision));
	}
	if (r >= 0)
		r = sd_bus_message_close_container(reply);
	if (r >= 0)
		r = sd_bus_send(NULL, reply, NULL);
	sd_bus_message_unref(reply);
	return r;
}

static int do_add_rule(struct hg_daemon *d, sd_bus_message *m)
{
	const char *exe, *pattern, *decision;
	char err[256] = "";
	struct hg_rule *added;
	int r = sd_bus_message_read(m, "sss", &exe, &pattern, &decision);
	if (r < 0)
		return r;
	int dec = hg_decision_parse(decision);
	if (dec < 0 || hg_rule_check(exe, pattern, decision, err, sizeof(err)) < 0)
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS, "%s",
										  err[0] ? err : "decision must be allow or deny");
	struct hg_rules backup = d->rules;
	backup.v = malloc((d->rules.n ? d->rules.n : 1) * sizeof(*backup.v));
	if (!backup.v)
		return -ENOMEM;
	memcpy(backup.v, d->rules.v, d->rules.n * sizeof(*backup.v));
	backup.cap = d->rules.n ? d->rules.n : 1;

	r = hg_rules_add(&d->rules, exe, pattern, dec, hg_path_ident, err, sizeof(err), &added);
	if (r < 0) {
		hg_rules_free(&backup);
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS, "%s", err);
	}
	char id[sizeof(added->id)];
	hg_strlcpy(id, added->id, sizeof(id));
	r = hg_daemon_commit_rules(d);
	if (r < 0) {
		hg_rules_free(&d->rules);
		d->rules = backup;
		hg_daemon_commit_rules(d);
		return sd_bus_reply_method_errnof(m, -r, "cannot save rules: %m");
	}
	hg_rules_free(&backup);
	sd_journal_print(LOG_NOTICE, "rule %s: %s %s %s", id, decision, exe, pattern);
	return sd_bus_reply_method_return(m, "s", id);
}

static int m_add_rule(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	return authorize(userdata, m, do_add_rule);
}

static int do_remove_rule(struct hg_daemon *d, sd_bus_message *m)
{
	const char *id;
	int r = sd_bus_message_read(m, "s", &id);
	if (r < 0)
		return r;
	struct hg_rule *ru = hg_rules_find(&d->rules, id);
	if (!ru)
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS, "no rule %s", id);
	struct hg_rule saved = *ru;
	hg_rules_remove(&d->rules, id);
	r = hg_daemon_commit_rules(d);
	if (r < 0) {
		struct hg_rule *back;
		char err[64];
		hg_rules_add(&d->rules, saved.exe, saved.pattern, saved.decision, hg_path_ident, err,
					 sizeof(err), &back);
		return sd_bus_reply_method_errnof(m, -r, "cannot save rules: %m");
	}
	sd_journal_print(LOG_NOTICE, "rule %s removed", saved.id);
	return sd_bus_reply_method_return(m, "");
}

static int m_remove_rule(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	return authorize(userdata, m, do_remove_rule);
}

static int append_event(sd_bus_message *msg, const struct hg_ev_rec *e, int in_struct)
{
	const char *sig = in_struct ? "(tssuussst)" : "tssuussst";
	return sd_bus_message_append(msg, sig, e->id, e->op, e->name, e->pid, e->uid, e->exe, e->comm,
								 e->verdict, e->time_usec);
}

static int m_recent_events(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	sd_bus_message *reply = NULL;
	uint32_t limit;
	int r = sd_bus_message_read(m, "u", &limit);
	if (r < 0)
		return r;
	size_t n = d->events.count < limit ? d->events.count : limit;
	r = sd_bus_message_new_method_return(m, &reply);
	if (r >= 0)
		r = sd_bus_message_open_container(reply, 'a', "(tssuussst)");
	/* Oldest first */
	for (size_t i = n; r >= 0 && i > 0; i--)
		r = append_event(reply, hg_events_nth(&d->events, i - 1), 1);
	if (r >= 0)
		r = sd_bus_message_close_container(reply);
	if (r >= 0)
		r = sd_bus_send(NULL, reply, NULL);
	sd_bus_message_unref(reply);
	return r;
}

static const sd_bus_vtable home_vtable[] = {
	SD_BUS_VTABLE_START(0),
	SD_BUS_METHOD("GetMode", "", "s", m_get_mode, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("GetTarget", "", "s", m_get_target, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("SetMode", "s", "", m_set_mode, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("ListRules", "", "a(ssss)", m_list_rules, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("AddRule", "sss", "s", m_add_rule, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("RemoveRule", "s", "", m_remove_rule, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("RecentEvents", "u", "a(tssuussst)", m_recent_events, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("GetEffectiveMode", "", "ss", hg_bus_get_effective_mode,
				  SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("RegisterAgent", "", "", hg_bus_register_agent, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("AckEvent", "t", "", hg_bus_ack_event, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_SIGNAL("Event", "tssuussst", 0),
	SD_BUS_VTABLE_END};

int hg_bus_setup(struct hg_daemon *d, const char *address)
{
	int r;
	if (address) {
		r = sd_bus_new(&d->bus);
		if (r >= 0)
			r = sd_bus_set_address(d->bus, address);
		if (r >= 0)
			r = sd_bus_set_bus_client(d->bus, 1);
		if (r >= 0)
			r = sd_bus_start(d->bus);
	} else {
		r = sd_bus_open_system(&d->bus);
	}
	if (r < 0)
		return r;
	r = sd_bus_add_object_vtable(d->bus, NULL, HG_BUS_PATH, HG_BUS_IFACE, home_vtable, d);
	if (r < 0)
		return r;
	r = sd_bus_request_name(d->bus, HG_BUS_NAME, 0);
	if (r < 0)
		return r;
	return sd_bus_attach_event(d->bus, d->loop, SD_EVENT_PRIORITY_NORMAL);
}

void hg_bus_emit_event(struct hg_daemon *d, const struct hg_ev_rec *e)
{
	sd_bus_message *sig = NULL;
	if (!d->bus)
		return;
	int r = sd_bus_message_new_signal(d->bus, &sig, HG_BUS_PATH, HG_BUS_IFACE, "Event");
	if (r >= 0)
		r = append_event(sig, e, 0);
	if (r >= 0)
		sd_bus_send(d->bus, sig, NULL);
	sd_bus_message_unref(sig);
}
