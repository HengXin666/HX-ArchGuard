/* Rule store: validation, persistence and the key encoding used by the BPF map */
#ifndef HG_RULES_H
#define HG_RULES_H

#include "homed_abi_user.h"
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define HG_RULE_IDENTS 4

struct hg_rule {
	char id[16];
	char exe[PATH_MAX]; /* "*" or an absolute path */
	char pattern[HG_NAME_MAX];
	int decision;
	/* Known identities of exe; old ones stay so running processes keep matching after upgrades */
	uint64_t dev[HG_RULE_IDENTS], ino[HG_RULE_IDENTS];
	int nident;
};

struct hg_rules {
	struct hg_rule *v;
	size_t n, cap;
};

typedef int (*hg_ident_fn)(const char *path, uint64_t *dev, uint64_t *ino);

int hg_decision_parse(const char *s);
const char *hg_decision_str(int d);
/* "*" any, "abc*" prefix (1..32 bytes before *), otherwise exact (< 64 bytes, no / or *) */
int hg_pattern_encode(const char *pat, uint32_t *plen, char name[HG_EXACT_MAX]);
int hg_rule_check(const char *exe, const char *pattern, const char *decision, char *err,
				  int errlen);

void hg_rules_free(struct hg_rules *rs);
struct hg_rule *hg_rules_find(struct hg_rules *rs, const char *id);
/* Adds or updates (same exe and pattern); resolves exe identity with fn */
int hg_rules_add(struct hg_rules *rs, const char *exe, const char *pattern, int decision,
				 hg_ident_fn fn, char *err, int errlen, struct hg_rule **out);
int hg_rules_remove(struct hg_rules *rs, const char *id);
int hg_rules_load(struct hg_rules *rs, const char *path, char *err, int errlen);
int hg_rules_save(const struct hg_rules *rs, const char *path);
/* Re-resolves exe paths; returns 1 when a new identity was learned */
int hg_rules_refresh(struct hg_rules *rs, hg_ident_fn fn);
/* Number of map keys of a rule and the key at index i */
int hg_rule_nkeys(const struct hg_rule *r);
void hg_rule_key(const struct hg_rule *r, int i, struct hg_rule_key *k);
/* Userspace model of the kernel verdict */
int hg_decide(const struct hg_rules *rs, uint64_t exe_dev, uint64_t exe_ino, const char *name,
			  int mode);

#endif
