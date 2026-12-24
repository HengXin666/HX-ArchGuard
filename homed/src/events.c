// Event decoding and history
#define _GNU_SOURCE
#include "events.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <systemd/sd-journal.h>
#include <unistd.h>

#define JOURNAL_PER_SEC 50

int hg_events_init(struct hg_events *e, size_t cap)
{
	memset(e, 0, sizeof(*e));
	e->ring = calloc(cap, sizeof(*e->ring));
	if (!e->ring)
		return -1;
	e->cap = cap;
	e->next_id = 1;
	return 0;
}

void hg_events_free(struct hg_events *e)
{
	free(e->ring);
	e->ring = NULL;
}

static const char *cache_get(struct hg_events *e, uint64_t ino, const char *name)
{
	for (size_t i = 0; i < sizeof(e->cache) / sizeof(e->cache[0]); i++)
		if (e->cache[i].ino == ino && !strcmp(e->cache[i].name, name))
			return e->cache[i].path;
	return NULL;
}

static void cache_put(struct hg_events *e, uint64_t ino, const char *name, const char *path)
{
	struct hg_exe_cache_ent *c =
		&e->cache[e->cache_next++ % (sizeof(e->cache) / sizeof(e->cache[0]))];
	c->ino = ino;
	hg_strlcpy(c->name, name, sizeof(c->name));
	hg_strlcpy(c->path, path, sizeof(c->path));
}

static int ino_is(const char *path, uint64_t ino)
{
	struct stat st;
	return stat(path, &st) == 0 && (uint64_t)st.st_ino == ino;
}

/* /proc/pid/exe while the process lives, else a cache, else common bin dirs */
static void resolve_exe(struct hg_events *e, const struct hg_event *raw, char *out, size_t n)
{
	char link[64], buf[HG_EXE_PATH_MAX];
	const char *hit;
	char exe_name[HG_EXE_NAME_LEN + 1];

	hg_strlcpy(exe_name, raw->exe_name, sizeof(exe_name));
	if (!raw->exe_ino) {
		hg_strlcpy(out, "[kernel]", n);
		return;
	}
	snprintf(link, sizeof(link), "/proc/%u/exe", raw->pid);
	ssize_t l = readlink(link, buf, sizeof(buf) - 1);
	if (l > 0 && ino_is(link, raw->exe_ino)) {
		buf[l] = 0;
		hg_strlcpy(out, buf, n);
		if (!cache_get(e, raw->exe_ino, exe_name))
			cache_put(e, raw->exe_ino, exe_name, buf);
		return;
	}
	hit = cache_get(e, raw->exe_ino, exe_name);
	if (hit) {
		hg_strlcpy(out, hit, n);
		return;
	}
	static const char *dirs[] = {"/usr/bin/", "/usr/local/bin/", "/usr/lib/", "/opt/"};
	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		snprintf(buf, sizeof(buf), "%s%s", dirs[i], exe_name);
		if (ino_is(buf, raw->exe_ino)) {
			cache_put(e, raw->exe_ino, exe_name, buf);
			hg_strlcpy(out, buf, n);
			return;
		}
	}
	snprintf(out, n, "?%s", exe_name);
}

static void journal(struct hg_events *e, const struct hg_ev_rec *r)
{
	uint64_t sec = r->time_usec / 1000000;
	if (sec != e->window_usec) {
		if (e->suppressed)
			sd_journal_send("MESSAGE=suppressed %u events in the previous second", e->suppressed,
							"PRIORITY=5", NULL);
		e->window_usec = sec;
		e->in_window = 0;
		e->suppressed = 0;
	}
	if (++e->in_window > JOURNAL_PER_SEC) {
		e->suppressed++;
		return;
	}
	sd_journal_send("MESSAGE=%s %s name=%s exe=%s comm=%s pid=%u uid=%u", r->verdict, r->op,
					r->name, r->exe, r->comm, r->pid, r->uid, "PRIORITY=%d",
					strcmp(r->verdict, "allowed") ? 5 : 6, "HG_EVENT_ID=%llu",
					(unsigned long long)r->id, "HG_OP=%s", r->op, "HG_NAME=%s", r->name,
					"HG_EXE=%s", r->exe, "HG_VERDICT=%s", r->verdict, NULL);
}

const struct hg_ev_rec *hg_events_add(struct hg_events *e, const struct hg_event *raw)
{
	struct hg_ev_rec *r = &e->ring[e->head];
	memset(r, 0, sizeof(*r));
	r->id = e->next_id++;
	r->op = hg_op_str(raw->op);
	r->verdict = hg_verdict_str(raw->verdict);
	r->pid = raw->pid;
	r->uid = raw->uid;
	r->time_usec = hg_boot_to_realtime_usec(raw->boot_ns);
	memcpy(r->name, raw->name, sizeof(r->name));
	r->name[sizeof(r->name) - 1] = 0;
	memcpy(r->comm, raw->comm, HG_COMM_LEN);
	r->comm[HG_COMM_LEN] = 0;
	resolve_exe(e, raw, r->exe, sizeof(r->exe));
	hg_utf8_sanitize(r->name);
	hg_utf8_sanitize(r->comm);
	hg_utf8_sanitize(r->exe);
	e->head = (e->head + 1) % e->cap;
	if (e->count < e->cap)
		e->count++;
	journal(e, r);
	return r;
}

const struct hg_ev_rec *hg_events_nth(const struct hg_events *e, size_t i)
{
	if (i >= e->count)
		return NULL;
	return &e->ring[(e->head + e->cap - 1 - i) % e->cap];
}
