// hx-archguard-homed: loads the LSM programs and serves the D-Bus interface
#define _GNU_SOURCE
#include "daemon.h"
#include "util.h"

#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-journal.h>
#include <unistd.h>

#define REFRESH_USEC (15 * 1000000ull)

static int on_sample(void *ctx, void *data, size_t size)
{
	struct hg_daemon *d = ctx;
	if (size < sizeof(struct hg_event))
		return 0;
	const struct hg_event *raw = data;
	const struct hg_ev_rec *r = hg_events_add(&d->events, raw);
	hg_bus_emit_event(d, r);
	if (raw->verdict == HG_V_DENIED)
		hg_daemon_denied(d, r->id);
	return 0;
}

static int on_ringbuf(sd_event_source *s, int fd, uint32_t revents, void *userdata)
{
	struct hg_daemon *d = userdata;
	hg_bpf_consume(&d->bpf);
	return 0;
}

int hg_daemon_commit_rules(struct hg_daemon *d)
{
	int r = hg_rules_save(&d->rules, d->cfg.rules);
	if (r < 0)
		return r;
	r = hg_bpf_sync_rules(&d->bpf, &d->rules);
	if (r < 0)
		sd_journal_print(LOG_ERR, "rule map update failed: %s", strerror(-r));
	return r;
}

static void arm_failsafe(struct hg_daemon *d)
{
	uint64_t next = hg_failsafe_next_deadline(&d->fs);
	if (!d->fs_timer)
		return;
	if (next)
		sd_event_source_set_time(d->fs_timer, next);
	sd_event_source_set_enabled(d->fs_timer, next ? SD_EVENT_ONESHOT : SD_EVENT_OFF);
}

int hg_daemon_apply_mode(struct hg_daemon *d)
{
	int eff = hg_failsafe_effective(&d->fs, d->mode);
	arm_failsafe(d);
	if (eff == d->applied)
		return 0;
	int r = hg_bpf_set_target(&d->bpf, d->tdev, d->tino, eff);
	if (r < 0) {
		sd_journal_print(LOG_ERR, "cannot set mode %s: %s", hg_mode_str(eff), strerror(-r));
		return r;
	}
	const char *why = hg_failsafe_reason(&d->fs, d->mode);
	sd_journal_print(why ? LOG_WARNING : LOG_NOTICE, "effective mode %s -> %s%s%s",
					 hg_mode_str(d->applied), hg_mode_str(eff), why ? ": " : "", why ? why : "");
	d->applied = eff;
	return 0;
}

int hg_daemon_set_mode(struct hg_daemon *d, int mode)
{
	int old = d->mode;
	d->mode = mode;
	int r = hg_daemon_apply_mode(d);
	if (r < 0) {
		d->mode = old;
		return r;
	}
	sd_journal_print(LOG_NOTICE, "mode %s -> %s", hg_mode_str(old), hg_mode_str(mode));
	return 0;
}

void hg_daemon_denied(struct hg_daemon *d, uint64_t event_id)
{
	uint64_t now = 0;
	sd_event_now(d->loop, CLOCK_MONOTONIC, &now);
	hg_failsafe_denied(&d->fs, event_id, now);
	arm_failsafe(d);
}

static int on_failsafe(sd_event_source *s, uint64_t usec, void *userdata)
{
	struct hg_daemon *d = userdata;
	if (hg_failsafe_tick(&d->fs, usec))
		sd_journal_print(LOG_WARNING, "no session agent answered a denied event within %ds",
						 d->cfg.agent_timeout_sec);
	hg_daemon_apply_mode(d);
	return 0;
}

/* Picks up new inodes of rule executables, e.g. after a package upgrade */
static int on_refresh(sd_event_source *s, uint64_t usec, void *userdata)
{
	struct hg_daemon *d = userdata;
	if (hg_rules_refresh(&d->rules, hg_path_ident)) {
		sd_journal_print(LOG_INFO, "rule executables changed on disk; map refreshed");
		hg_bpf_sync_rules(&d->bpf, &d->rules);
	}
	sd_event_source_set_time(s, usec + REFRESH_USEC);
	return 0;
}

static int on_hup(sd_event_source *s, const struct signalfd_siginfo *si, void *userdata)
{
	struct hg_daemon *d = userdata;
	struct hg_rules fresh = {0};
	char err[256] = "";
	if (hg_rules_load(&fresh, d->cfg.rules, err, sizeof(err)) < 0) {
		sd_journal_print(LOG_ERR, "reload failed, keeping current rules: %s", err);
		hg_rules_free(&fresh);
		return 0;
	}
	hg_rules_refresh(&fresh, hg_path_ident);
	hg_rules_free(&d->rules);
	d->rules = fresh;
	hg_bpf_sync_rules(&d->bpf, &d->rules);
	sd_journal_print(LOG_NOTICE, "reloaded %zu rules", d->rules.n);
	return 0;
}

static void usage(void)
{
	fprintf(stderr, "usage: hx-archguard-homed [--config FILE] [--target DIR] [--mode MODE]\n"
					"         [--rules FILE] [--bus-address ADDR [--no-polkit]] [--check]\n");
}

static int ensure_dir_of(const char *file)
{
	char dir[PATH_MAX];
	hg_strlcpy(dir, file, sizeof(dir));
	char *slash = strrchr(dir, '/');
	if (!slash || slash == dir)
		return 0;
	*slash = 0;
	if (mkdir(dir, 0755) < 0 && errno != EEXIST)
		return -errno;
	return 0;
}

int main(int argc, char **argv)
{
	static const struct option opts[] = {{"config", required_argument, 0, 'c'},
										 {"target", required_argument, 0, 't'},
										 {"mode", required_argument, 0, 'm'},
										 {"rules", required_argument, 0, 'r'},
										 {"bus-address", required_argument, 0, 'b'},
										 {"no-polkit", no_argument, 0, 'P'},
										 {"check", no_argument, 0, 'C'},
										 {"help", no_argument, 0, 'h'},
										 {0}};
	const char *conf = HG_DEFAULT_CONF, *target = NULL, *mode = NULL, *rules = NULL;
	const char *bus_addr = NULL;
	int no_polkit = 0, check = 0, c, r;
	char err[512] = "";
	static struct hg_daemon d;

	while ((c = getopt_long(argc, argv, "c:t:m:r:b:PCh", opts, NULL)) != -1) {
		switch (c) {
		case 'c': conf = optarg; break;
		case 't': target = optarg; break;
		case 'm': mode = optarg; break;
		case 'r': rules = optarg; break;
		case 'b': bus_addr = optarg; break;
		case 'P': no_polkit = 1; break;
		case 'C': check = 1; break;
		default: usage(); return c == 'h' ? 0 : 2;
		}
	}
	if (no_polkit && !bus_addr) {
		fprintf(stderr, "--no-polkit is only allowed with a private --bus-address\n");
		return 2;
	}
	hg_config_defaults(&d.cfg);
	if (access(conf, F_OK) == 0 || conf != (const char *)HG_DEFAULT_CONF) {
		if (hg_config_load(&d.cfg, conf, err, sizeof(err)) < 0) {
			fprintf(stderr, "config: %s\n", err);
			return 1;
		}
	}
	if (target && target[0] == '/')
		hg_strlcpy(d.cfg.target, target, sizeof(d.cfg.target));
	if (rules && rules[0] == '/')
		hg_strlcpy(d.cfg.rules, rules, sizeof(d.cfg.rules));
	if (mode && (d.cfg.mode = hg_mode_parse(mode)) < 0) {
		fprintf(stderr, "bad mode %s\n", mode);
		return 2;
	}
	if (hg_config_resolve_target(&d.cfg, err, sizeof(err)) < 0) {
		fprintf(stderr, "config: %s\n", err);
		return 1;
	}
	struct stat st;
	if (stat(d.cfg.target, &st) < 0 || !S_ISDIR(st.st_mode) ||
		hg_path_ident(d.cfg.target, &d.tdev, &d.tino) < 0) {
		fprintf(stderr, "target %s is not a usable directory\n", d.cfg.target);
		return 1;
	}
	if (hg_rules_load(&d.rules, d.cfg.rules, err, sizeof(err)) < 0) {
		fprintf(stderr, "rules: %s\n", err);
		return 1;
	}
	hg_rules_refresh(&d.rules, hg_path_ident);
	if (check) {
		printf("target=%s dev=%llu ino=%llu mode=%s rules=%zu\n", d.cfg.target,
			   (unsigned long long)d.tdev, (unsigned long long)d.tino, hg_mode_str(d.cfg.mode),
			   d.rules.n);
		return 0;
	}
#ifndef HG_FAKE_BPF
	if (geteuid() != 0) {
		fprintf(stderr, "must run as root\n");
		return 1;
	}
#endif
	d.tuid = st.st_uid;
	hg_failsafe_init(&d.fs, (uint64_t)d.cfg.agent_timeout_sec * 1000000ull, d.cfg.no_agent);
	d.use_polkit = !no_polkit;
	if (hg_events_init(&d.events, 2000) < 0 || ensure_dir_of(d.cfg.rules) < 0)
		return 1;

	r = hg_bpf_open(&d.bpf, on_sample, &d, err, sizeof(err));
	if (r < 0) {
		/* Nothing is attached at this point, so nothing is enforced */
		sd_journal_print(LOG_ERR, "BPF unavailable, exiting without effect: %s", err);
		fprintf(stderr, "BPF unavailable: %s\n", err);
		return 1;
	}
	hg_bpf_sync_rules(&d.bpf, &d.rules);

	sigset_t mask;
	sigemptyset(&mask);
	sigaddset(&mask, SIGTERM);
	sigaddset(&mask, SIGINT);
	sigaddset(&mask, SIGHUP);
	sigprocmask(SIG_BLOCK, &mask, NULL);
	r = sd_event_default(&d.loop);
	if (r >= 0)
		r = sd_event_add_signal(d.loop, NULL, SIGTERM, NULL, NULL);
	if (r >= 0)
		r = sd_event_add_signal(d.loop, NULL, SIGINT, NULL, NULL);
	if (r >= 0)
		r = sd_event_add_signal(d.loop, NULL, SIGHUP, on_hup, &d);
	if (r >= 0)
		r = sd_event_add_io(d.loop, NULL, hg_bpf_fd(&d.bpf), EPOLLIN, on_ringbuf, &d);
	if (r >= 0)
		r = sd_event_add_time(d.loop, &d.fs_timer, CLOCK_MONOTONIC, 1, 100000, on_failsafe, &d);
	if (r >= 0)
		r = sd_event_source_set_enabled(d.fs_timer, SD_EVENT_OFF);
	uint64_t now;
	sd_event_now(d.loop, CLOCK_MONOTONIC, &now);
	if (r >= 0)
		r = sd_event_add_time(d.loop, NULL, CLOCK_MONOTONIC, now + REFRESH_USEC, 1000000,
							  on_refresh, &d);
	if (r >= 0)
		r = hg_bus_setup(&d, bus_addr);
	if (r < 0) {
		fprintf(stderr, "setup failed: %s\n", strerror(-r));
		sd_journal_print(LOG_ERR, "setup failed, exiting without effect: %s", strerror(-r));
		hg_bpf_close(&d.bpf);
		return 1;
	}
	d.mode = d.applied = HG_MODE_OFF;
	hg_daemon_set_mode(&d, d.cfg.mode);
	sd_journal_print(LOG_NOTICE,
					 "guarding %s (dev %llu ino %llu) mode %s (effective %s), %zu rules",
					 d.cfg.target, (unsigned long long)d.tdev, (unsigned long long)d.tino,
					 hg_mode_str(d.mode), hg_mode_str(d.applied), d.rules.n);
	sd_notify(0, "READY=1");

	r = sd_event_loop(d.loop);

	sd_notify(0, "STOPPING=1");
	hg_bpf_set_target(&d.bpf, 0, 0, HG_MODE_OFF);
	hg_bpf_close(&d.bpf);
	sd_journal_print(LOG_NOTICE, "stopped; programs detached");
	sd_bus_track_unref(d.agents);
	sd_event_source_unref(d.fs_timer);
	sd_bus_flush_close_unref(d.bus);
	sd_event_unref(d.loop);
	hg_rules_free(&d.rules);
	hg_events_free(&d.events);
	return r < 0 ? 1 : 0;
}
