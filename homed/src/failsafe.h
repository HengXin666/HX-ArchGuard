/* Whether enforce may block right now: only while a session agent is registered and answers */
#ifndef HG_FAILSAFE_H
#define HG_FAILSAFE_H

#include <stddef.h>
#include <stdint.h>

#define HG_FS_PENDING 64

struct hg_failsafe {
	uint64_t timeout_usec;
	int no_agent;	 /* effective mode while no agent answers: HG_MODE_AUDIT or HG_MODE_ENFORCE */
	unsigned agents; /* registered session agents */
	int tripped;	 /* a denied event went unanswered past the timeout */
	size_t n;		 /* denied events waiting for an answer, oldest first */
	uint64_t id[HG_FS_PENDING], deadline[HG_FS_PENDING];
};

void hg_failsafe_init(struct hg_failsafe *f, uint64_t timeout_usec, int no_agent);
/* Agent count changed; any change forgets pending events and a past timeout */
void hg_failsafe_agents(struct hg_failsafe *f, unsigned agents);
void hg_failsafe_denied(struct hg_failsafe *f, uint64_t id, uint64_t now_usec);
/* Any answer, even a late one, shows the agent is alive */
void hg_failsafe_ack(struct hg_failsafe *f, uint64_t id);
/* Returns 1 when an event just went past its deadline */
int hg_failsafe_tick(struct hg_failsafe *f, uint64_t now_usec);
/* Earliest pending deadline, 0 when nothing waits */
uint64_t hg_failsafe_next_deadline(const struct hg_failsafe *f);
int hg_failsafe_effective(const struct hg_failsafe *f, int configured);
/* Why the effective mode differs from the configured one, NULL when it does not */
const char *hg_failsafe_reason(const struct hg_failsafe *f, int configured);

#endif
