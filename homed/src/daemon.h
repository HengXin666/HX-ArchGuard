/* Daemon state shared by main and the D-Bus service */
#ifndef HG_DAEMON_H
#define HG_DAEMON_H

#include "bpfctl.h"
#include "config.h"
#include "events.h"
#include "rules.h"
#include <systemd/sd-bus.h>
#include <systemd/sd-event.h>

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
	int mode;
	int use_polkit;
	sd_event *loop;
	sd_bus *bus;
};

int hg_bus_setup(struct hg_daemon *d, const char *address);
void hg_bus_emit_event(struct hg_daemon *d, const struct hg_ev_rec *r);
/* Applies the rule set to the BPF map and persists it */
int hg_daemon_commit_rules(struct hg_daemon *d);
int hg_daemon_set_mode(struct hg_daemon *d, int mode);

#endif
