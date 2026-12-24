// Rule validation, JSON persistence and verdict model
#include "rules.h"
#include "json.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int hg_decision_parse(const char *s)
{
	if (!strcmp(s, "allow"))
		return HG_DEC_ALLOW;
	if (!strcmp(s, "deny"))
		return HG_DEC_DENY;
	return -EINVAL;
}

const char *hg_decision_str(int d)
{
	return d == HG_DEC_ALLOW ? "allow" : d == HG_DEC_DENY ? "deny" : "?";
}

int hg_pattern_encode(const char *pat, uint32_t *plen, char name[HG_EXACT_MAX])
{
	size_t len = strlen(pat);
	memset(name, 0, HG_EXACT_MAX);
	if (len == 0 || strchr(pat, '/'))
		return -EINVAL;
	if (!strcmp(pat, "*")) {
		*plen = 0;
		return 0;
	}
	const char *star = strchr(pat, '*');
	if (star) {
		if (star != pat + len - 1 || len - 1 > HG_PREFIX_MAX)
			return -EINVAL;
		*plen = len - 1;
		memcpy(name, pat, len - 1);
		return 0;
	}
	if (len >= HG_EXACT_MAX || !strcmp(pat, ".") || !strcmp(pat, ".."))
		return -EINVAL;
	*plen = HG_PLEN_EXACT;
	memcpy(name, pat, len);
	return 0;
}

int hg_rule_check(const char *exe, const char *pattern, const char *decision, char *err, int errlen)
{
	uint32_t plen;
	char name[HG_EXACT_MAX];
	if (strcmp(exe, "*") && (exe[0] != '/' || strlen(exe) >= PATH_MAX)) {
		snprintf(err, errlen, "exe must be * or an absolute path");
		return -EINVAL;
	}
	if (hg_pattern_encode(pattern, &plen, name) < 0) {
		snprintf(err, errlen,
				 "pattern must be *, a prefix of at most %d bytes followed by *, or an exact "
				 "name shorter than %d bytes, without /",
				 HG_PREFIX_MAX, HG_EXACT_MAX);
		return -EINVAL;
	}
	if (decision && hg_decision_parse(decision) < 0) {
		snprintf(err, errlen, "decision must be allow or deny");
		return -EINVAL;
	}
	return 0;
}

void hg_rules_free(struct hg_rules *rs)
{
	free(rs->v);
	memset(rs, 0, sizeof(*rs));
}

struct hg_rule *hg_rules_find(struct hg_rules *rs, const char *id)
{
	for (size_t i = 0; i < rs->n; i++)
		if (!strcmp(rs->v[i].id, id))
			return &rs->v[i];
	return NULL;
}

static void learn_ident(struct hg_rule *r, uint64_t dev, uint64_t ino, int *changed)
{
	for (int i = 0; i < r->nident; i++)
		if (r->dev[i] == dev && r->ino[i] == ino)
			return;
	if (r->nident == HG_RULE_IDENTS) {
		memmove(r->dev, r->dev + 1, sizeof(r->dev[0]) * (HG_RULE_IDENTS - 1));
		memmove(r->ino, r->ino + 1, sizeof(r->ino[0]) * (HG_RULE_IDENTS - 1));
		r->nident--;
	}
	r->dev[r->nident] = dev;
	r->ino[r->nident] = ino;
	r->nident++;
	*changed = 1;
}

static int resolve(struct hg_rule *r, hg_ident_fn fn, int *changed)
{
	uint64_t dev, ino;
	if (!strcmp(r->exe, "*"))
		return 0;
	int e = fn(r->exe, &dev, &ino);
	if (e < 0)
		return e;
	learn_ident(r, dev, ino, changed);
	return 0;
}

int hg_rules_add(struct hg_rules *rs, const char *exe, const char *pattern, int decision,
				 hg_ident_fn fn, char *err, int errlen, struct hg_rule **out)
{
	int changed = 0;
	if (hg_rule_check(exe, pattern, NULL, err, errlen) < 0)
		return -EINVAL;
	if (decision != HG_DEC_ALLOW && decision != HG_DEC_DENY) {
		snprintf(err, errlen, "decision must be allow or deny");
		return -EINVAL;
	}
	for (size_t i = 0; i < rs->n; i++) {
		struct hg_rule *r = &rs->v[i];
		if (!strcmp(r->exe, exe) && !strcmp(r->pattern, pattern)) {
			r->decision = decision;
			resolve(r, fn, &changed);
			*out = r;
			return 0;
		}
	}
	struct hg_rule nr = {.decision = decision};
	hg_strlcpy(nr.exe, exe, sizeof(nr.exe));
	hg_strlcpy(nr.pattern, pattern, sizeof(nr.pattern));
	do {
		if (hg_random_id(nr.id, sizeof(nr.id)) < 0)
			return -EIO;
	} while (hg_rules_find(rs, nr.id));
	int e = resolve(&nr, fn, &changed);
	if (e < 0) {
		snprintf(err, errlen, "cannot stat %s: %s", exe, strerror(-e));
		return e;
	}
	if (rs->n == rs->cap) {
		size_t cap = rs->cap ? rs->cap * 2 : 16;
		struct hg_rule *v = realloc(rs->v, cap * sizeof(*v));
		if (!v)
			return -ENOMEM;
		rs->v = v;
		rs->cap = cap;
	}
	rs->v[rs->n] = nr;
	*out = &rs->v[rs->n++];
	return 0;
}

int hg_rules_remove(struct hg_rules *rs, const char *id)
{
	struct hg_rule *r = hg_rules_find(rs, id);
	if (!r)
		return -ENOENT;
	size_t i = r - rs->v;
	memmove(r, r + 1, (rs->n - i - 1) * sizeof(*r));
	rs->n--;
	return 0;
}

int hg_rules_load(struct hg_rules *rs, const char *path, char *err, int errlen)
{
	FILE *f = fopen(path, "re");
	if (!f) {
		if (errno == ENOENT)
			return 0;
		snprintf(err, errlen, "cannot open %s: %s", path, strerror(errno));
		return -errno;
	}
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = sz >= 0 && sz < (8 << 20) ? malloc(sz + 1) : NULL;
	if (!buf || fread(buf, 1, sz, f) != (size_t)sz) {
		fclose(f);
		free(buf);
		snprintf(err, errlen, "cannot read %s", path);
		return -EIO;
	}
	fclose(f);
	buf[sz] = 0;
	struct hg_json *root = hg_json_parse(buf);
	free(buf);
	const struct hg_json *arr = hg_json_get(root, "rules");
	if (!root || !arr || arr->type != HJ_ARR) {
		hg_json_free(root);
		snprintf(err, errlen, "%s: not a rules file", path);
		return -EINVAL;
	}
	int r = 0;
	for (const struct hg_json *e = arr->child; e; e = e->next) {
		const char *id = hg_json_str(e, "id"), *exe = hg_json_str(e, "exe");
		const char *pat = hg_json_str(e, "pattern"), *dec = hg_json_str(e, "decision");
		if (!id || !exe || !pat || !dec || strlen(id) >= sizeof(rs->v[0].id) ||
			hg_rule_check(exe, pat, dec, err, errlen) < 0 || hg_rules_find(rs, id)) {
			snprintf(err, errlen, "%s: invalid rule entry", path);
			r = -EINVAL;
			break;
		}
		if (rs->n == rs->cap) {
			size_t cap = rs->cap ? rs->cap * 2 : 16;
			struct hg_rule *v = realloc(rs->v, cap * sizeof(*v));
			if (!v) {
				r = -ENOMEM;
				break;
			}
			rs->v = v;
			rs->cap = cap;
		}
		struct hg_rule *nr = &rs->v[rs->n++];
		memset(nr, 0, sizeof(*nr));
		hg_strlcpy(nr->id, id, sizeof(nr->id));
		hg_strlcpy(nr->exe, exe, sizeof(nr->exe));
		hg_strlcpy(nr->pattern, pat, sizeof(nr->pattern));
		nr->decision = hg_decision_parse(dec);
	}
	hg_json_free(root);
	return r;
}

int hg_rules_save(const struct hg_rules *rs, const char *path)
{
	char tmp[PATH_MAX + 8];
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *f = fopen(tmp, "we");
	if (!f)
		return -errno;
	fprintf(f, "{\n  \"version\": 1,\n  \"rules\": [");
	for (size_t i = 0; i < rs->n; i++) {
		const struct hg_rule *r = &rs->v[i];
		fprintf(f, "%s\n    {\"id\": ", i ? "," : "");
		hg_json_write_str(f, r->id);
		fprintf(f, ", \"exe\": ");
		hg_json_write_str(f, r->exe);
		fprintf(f, ", \"pattern\": ");
		hg_json_write_str(f, r->pattern);
		fprintf(f, ", \"decision\": \"%s\"}", hg_decision_str(r->decision));
	}
	fprintf(f, "%s]\n}\n", rs->n ? "\n  " : "");
	if (fflush(f) || fsync(fileno(f))) {
		fclose(f);
		unlink(tmp);
		return -EIO;
	}
	fclose(f);
	if (rename(tmp, path) < 0) {
		int e = -errno;
		unlink(tmp);
		return e;
	}
	return 0;
}

int hg_rules_refresh(struct hg_rules *rs, hg_ident_fn fn)
{
	int changed = 0;
	for (size_t i = 0; i < rs->n; i++)
		resolve(&rs->v[i], fn, &changed);
	return changed;
}

int hg_rule_nkeys(const struct hg_rule *r)
{
	return strcmp(r->exe, "*") ? r->nident : 1;
}

void hg_rule_key(const struct hg_rule *r, int i, struct hg_rule_key *k)
{
	memset(k, 0, sizeof(*k));
	if (strcmp(r->exe, "*")) {
		k->exe_dev = r->dev[i];
		k->exe_ino = r->ino[i];
	}
	hg_pattern_encode(r->pattern, &k->plen, k->name);
}

static int key_matches(const struct hg_rule_key *k, uint64_t dev, uint64_t ino, const char *name)
{
	size_t nlen = strlen(name);
	if (k->exe_dev != dev || k->exe_ino != ino)
		return 0;
	if (k->plen == 0)
		return 1;
	if (k->plen == HG_PLEN_EXACT)
		return nlen < HG_EXACT_MAX && !strcmp(k->name, name);
	return k->plen <= nlen && !memcmp(k->name, name, k->plen);
}

int hg_decide(const struct hg_rules *rs, uint64_t exe_dev, uint64_t exe_ino, const char *name,
			  int mode)
{
	unsigned bits = 0;
	struct hg_rule_key k;
	for (size_t i = 0; i < rs->n; i++) {
		for (int j = 0; j < hg_rule_nkeys(&rs->v[i]); j++) {
			hg_rule_key(&rs->v[i], j, &k);
			if (key_matches(&k, exe_dev, exe_ino, name) || key_matches(&k, 0, 0, name))
				bits |= rs->v[i].decision;
		}
	}
	if (!(bits & HG_DEC_DENY) && (bits & HG_DEC_ALLOW))
		return HG_V_ALLOWED;
	return mode == HG_MODE_ENFORCE ? HG_V_DENIED : HG_V_WOULD_DENY;
}
