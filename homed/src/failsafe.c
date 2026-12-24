// Fail-open guard for enforce: no answering session agent means audit
#include "failsafe.h"
#include "homed_abi_user.h"

#include <string.h>

void hg_failsafe_init(struct hg_failsafe *f, uint64_t timeout_usec, int no_agent)
{
	memset(f, 0, sizeof(*f));
	f->timeout_usec = timeout_usec;
	f->no_agent = no_agent;
}

void hg_failsafe_agents(struct hg_failsafe *f, unsigned agents)
{
	f->agents = agents;
	f->tripped = 0;
	f->n = 0;
}

void hg_failsafe_denied(struct hg_failsafe *f, uint64_t id, uint64_t now_usec)
{
	if (!f->agents || f->tripped)
		return;
	if (f->n == HG_FS_PENDING) {
		memmove(f->id, f->id + 1, (HG_FS_PENDING - 1) * sizeof(f->id[0]));
		memmove(f->deadline, f->deadline + 1, (HG_FS_PENDING - 1) * sizeof(f->deadline[0]));
		f->n--;
	}
	f->id[f->n] = id;
	f->deadline[f->n] = now_usec + f->timeout_usec;
	f->n++;
}

void hg_failsafe_ack(struct hg_failsafe *f, uint64_t id)
{
	f->tripped = 0;
	for (size_t i = 0; i < f->n; i++) {
		if (f->id[i] != id)
			continue;
		memmove(f->id + i, f->id + i + 1, (f->n - i - 1) * sizeof(f->id[0]));
		memmove(f->deadline + i, f->deadline + i + 1, (f->n - i - 1) * sizeof(f->deadline[0]));
		f->n--;
		return;
	}
}

int hg_failsafe_tick(struct hg_failsafe *f, uint64_t now_usec)
{
	if (!f->n || f->deadline[0] > now_usec)
		return 0;
	f->tripped = 1;
	f->n = 0;
	return 1;
}

uint64_t hg_failsafe_next_deadline(const struct hg_failsafe *f)
{
	return f->n ? f->deadline[0] : 0;
}

const char *hg_failsafe_reason(const struct hg_failsafe *f, int configured)
{
	if (configured != HG_MODE_ENFORCE || f->no_agent == HG_MODE_ENFORCE)
		return NULL;
	if (!f->agents)
		return "no session agent";
	if (f->tripped)
		return "session agent did not answer";
	return NULL;
}

int hg_failsafe_effective(const struct hg_failsafe *f, int configured)
{
	return hg_failsafe_reason(f, configured) ? HG_MODE_AUDIT : configured;
}
