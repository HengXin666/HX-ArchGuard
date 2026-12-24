/* Decoded events: recent history, exe path resolution and journal logging */
#ifndef HG_EVENTS_H
#define HG_EVENTS_H

#include "homed_abi_user.h"
#include <stddef.h>
#include <stdint.h>

#define HG_EXE_PATH_MAX 512

struct hg_ev_rec {
	uint64_t id;
	const char *op;
	char name[HG_NAME_MAX];
	uint32_t pid, uid;
	char exe[HG_EXE_PATH_MAX];
	char comm[HG_COMM_LEN + 1];
	const char *verdict;
	uint64_t time_usec;
};

struct hg_exe_cache_ent {
	uint64_t ino;
	char name[HG_EXE_NAME_LEN];
	char path[HG_EXE_PATH_MAX];
};

struct hg_events {
	struct hg_ev_rec *ring;
	size_t cap, count, head; /* head = index of the next write */
	uint64_t next_id;
	struct hg_exe_cache_ent cache[256];
	size_t cache_next;
	/* journal rate limit */
	uint64_t window_usec;
	unsigned in_window, suppressed;
};

int hg_events_init(struct hg_events *e, size_t cap);
void hg_events_free(struct hg_events *e);
/* Decodes a raw event, stores it and logs it to the journal */
const struct hg_ev_rec *hg_events_add(struct hg_events *e, const struct hg_event *raw);
/* i-th most recent record, 0 = newest */
const struct hg_ev_rec *hg_events_nth(const struct hg_events *e, size_t i);

#endif
