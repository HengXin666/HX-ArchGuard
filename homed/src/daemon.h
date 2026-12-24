/* Daemon state shared by main and the D-Bus service */
#ifndef HG_DAEMON_H
#define HG_DAEMON_H

#include "bpfctl.h"
#include "config.h"
#include "events.h"
#include "failsafe.h"
#include "rules.h"
#include <systemd/sd-bus.h>
#include <systemd/sd-event.h>
#include <sys/types.h>

#define HG_BUS_NAME "org.hx.ArchGuard1"
#define HG_BUS_PATH "/org/hx/ArchGuard1"
#define HG_BUS_IFACE "org.hx.ArchGuard1.Home"
#define HG_POLKIT_ACTION "org.hx.archguard.manage"

struct hg_daemon {
	struct hg_config cfg;
	struct hg_rules rules;
	struct hg_events events;
	struct hg_bpf bpf;
	uint64_t tdev, tino;
	uid_t tuid;	 /* owner of the target; its session agents may register */
	int mode;	 /* configured: homed.conf or SetMode */
	int applied; /* in the BPF map: mode, or audit while the failsafe holds enforce back */
	int use_polkit;
	struct hg_failsafe fs;
	sd_bus_track *agents;
	sd_event_source *fs_timer;
	sd_event *loop;
	sd_bus *bus;
};

int hg_bus_setup(struct hg_daemon *d, const char *address);
void hg_bus_emit_event(struct hg_daemon *d, const struct hg_ev_rec *r);
/* Applies the rule set to the BPF map and persists it */
int hg_daemon_commit_rules(struct hg_daemon *d);
int hg_daemon_set_mode(struct hg_daemon *d, int mode);
/* Puts the effective mode into the BPF map and re-arms the answer timeout */
int hg_daemon_apply_mode(struct hg_daemon *d);
void hg_daemon_denied(struct hg_daemon *d, uint64_t event_id);

/* bus_agent.c: session agent registration and answers */
int hg_bus_get_effective_mode(sd_bus_message *m, void *userdata, sd_bus_error *err);
int hg_bus_register_agent(sd_bus_message *m, void *userdata, sd_bus_error *err);
int hg_bus_ack_event(sd_bus_message *m, void *userdata, sd_bus_error *err);

#endif
