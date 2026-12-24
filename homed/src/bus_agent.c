// Session agents on D-Bus: registration, answers to denied events, the effective mode
#include "daemon.h"
#include "util.h"

#include <systemd/sd-journal.h>

static int agents_gone(sd_bus_track *t, void *userdata)
{
	struct hg_daemon *d = userdata;
	/* an empty track left alive is dispatched again on every loop iteration */
	d->agents = sd_bus_track_unref(d->agents);
	hg_failsafe_agents(&d->fs, 0);
	sd_journal_print(LOG_NOTICE, "last session agent left the bus");
	hg_daemon_apply_mode(d);
	return 0;
}

int hg_bus_get_effective_mode(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	const char *why = hg_failsafe_reason(&d->fs, d->mode);
	return sd_bus_reply_method_return(m, "ss", hg_mode_str(d->applied), why ? why : "");
}

/* Only the guarded user (or root) may stand in as the agent that answers for that home */
int hg_bus_register_agent(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	sd_bus_creds *creds = NULL;
	uid_t euid = (uid_t)-1;
	int r = sd_bus_query_sender_creds(m, SD_BUS_CREDS_EUID, &creds);
	if (r >= 0)
		r = sd_bus_creds_get_euid(creds, &euid);
	sd_bus_creds_unref(creds);
	if (r < 0 || (euid != 0 && euid != d->tuid))
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_ACCESS_DENIED,
										  "only the owner of the guarded directory may register");
	if (!d->agents && (r = sd_bus_track_new(d->bus, &d->agents, agents_gone, d)) < 0)
		return r;
	const char *sender = sd_bus_message_get_sender(m);
	if (sd_bus_track_count_name(d->agents, sender) == 0) {
		r = sd_bus_track_add_name(d->agents, sender);
		if (r < 0)
			return r;
		sd_journal_print(LOG_NOTICE, "session agent %s registered (uid %u), %u present", sender,
						 (unsigned)euid, sd_bus_track_count(d->agents));
		hg_failsafe_agents(&d->fs, sd_bus_track_count(d->agents));
		hg_daemon_apply_mode(d);
	}
	return sd_bus_reply_method_return(m, "");
}

int hg_bus_ack_event(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	struct hg_daemon *d = userdata;
	uint64_t id;
	int r = sd_bus_message_read(m, "t", &id);
	if (r < 0)
		return r;
	if (!d->agents || sd_bus_track_count_name(d->agents, sd_bus_message_get_sender(m)) == 0)
		return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_ACCESS_DENIED,
										  "call RegisterAgent first");
	hg_failsafe_ack(&d->fs, id);
	hg_daemon_apply_mode(d);
	return sd_bus_reply_method_return(m, "");
}
