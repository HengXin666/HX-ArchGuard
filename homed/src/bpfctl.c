// libbpf loader for the embedded object
#include "bpfctl.h"
#include "util.h"

#include <bpf/bpf.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char hg_bpf_obj_start[], hg_bpf_obj_end[];

static int quiet_print(enum libbpf_print_level level, const char *fmt, va_list ap)
{
	if (level == LIBBPF_DEBUG)
		return 0;
	return vfprintf(stderr, fmt, ap);
}

int hg_bpf_open(struct hg_bpf *b, ring_buffer_sample_fn cb, void *ctx, char *err, int errlen)
{
	static const char *progs[HG_NPROGS] = {"hg_mkdir", "hg_mknod", "hg_symlink", "hg_link",
										   "hg_rename"};
	int e;

	memset(b, 0, sizeof(*b));
	libbpf_set_print(quiet_print);
	LIBBPF_OPTS(bpf_object_open_opts, opts, .object_name = "hx_archguard_homed");
	b->obj = bpf_object__open_mem(hg_bpf_obj_start, hg_bpf_obj_end - hg_bpf_obj_start, &opts);
	if (!b->obj) {
		e = -errno;
		snprintf(err, errlen, "open BPF object: %s", strerror(-e));
		return e;
	}
	e = bpf_object__load(b->obj);
	if (e) {
		snprintf(err, errlen, "load BPF object: %s", strerror(-e));
		goto fail;
	}
	b->target_fd = bpf_object__find_map_fd_by_name(b->obj, "hg_target");
	b->rules_fd = bpf_object__find_map_fd_by_name(b->obj, "hg_rules");
	int ev_fd = bpf_object__find_map_fd_by_name(b->obj, "hg_events");
	if (b->target_fd < 0 || b->rules_fd < 0 || ev_fd < 0) {
		snprintf(err, errlen, "BPF maps missing");
		e = -ENOENT;
		goto fail;
	}
	b->rb = ring_buffer__new(ev_fd, cb, ctx, NULL);
	if (!b->rb) {
		e = -errno;
		snprintf(err, errlen, "ring buffer: %s", strerror(-e));
		goto fail;
	}
	/* Mode starts at off (zeroed map) until the daemon sets the target */
	for (int i = 0; i < HG_NPROGS; i++) {
		struct bpf_program *p = bpf_object__find_program_by_name(b->obj, progs[i]);
		struct bpf_link *l = p ? bpf_program__attach_lsm(p) : NULL;
		if (!l) {
			e = p ? -errno : -ENOENT;
			snprintf(err, errlen, "attach %s: %s", progs[i], strerror(-e));
			goto fail;
		}
		b->links[b->nlinks++] = l;
	}
	return 0;
fail:
	hg_bpf_close(b);
	return e;
}

int hg_bpf_set_target(struct hg_bpf *b, uint64_t dev, uint64_t ino, int mode)
{
	__u32 zero = 0;
	struct hg_target t = {.dev = dev, .ino = ino, .mode = mode};
	return bpf_map_update_elem(b->target_fd, &zero, &t, BPF_ANY) ? -errno : 0;
}

static int key_eq(const struct hg_rule_key *a, const struct hg_rule_key *b)
{
	return !memcmp(a, b, sizeof(*a));
}

int hg_bpf_sync_rules(struct hg_bpf *b, const struct hg_rules *rs)
{
	size_t n = 0, cap = 0;
	struct hg_rule_key *want = NULL, key;
	__u32 *dec = NULL;
	int r = 0;

	for (size_t i = 0; i < rs->n; i++) {
		const struct hg_rule *ru = &rs->v[i];
		for (int j = 0; j < hg_rule_nkeys(ru); j++) {
			hg_rule_key(ru, j, &key);
			size_t k = 0;
			while (k < n && !key_eq(&want[k], &key))
				k++;
			if (k < n) {
				/* Same key from two rules: both bits, deny wins like in the kernel */
				dec[k] |= ru->decision;
				continue;
			}
			if (n == cap) {
				cap = cap ? cap * 2 : 64;
				struct hg_rule_key *nw = realloc(want, cap * sizeof(*nw));
				__u32 *nd = realloc(dec, cap * sizeof(*nd));
				if (nw)
					want = nw;
				if (nd)
					dec = nd;
				if (!nw || !nd) {
					free(want);
					free(dec);
					return -ENOMEM;
				}
			}
			want[n] = key;
			dec[n++] = ru->decision;
		}
	}
	for (size_t k = 0; k < n; k++) {
		struct hg_rule_val v = {.decision = dec[k]};
		if (bpf_map_update_elem(b->rules_fd, &want[k], &v, BPF_ANY))
			r = -errno;
	}
	/* Add before delete so allow rules never disappear briefly */
	struct hg_rule_key cur, next, *prev = NULL;
	for (;;) {
		if (bpf_map_get_next_key(b->rules_fd, prev, &next))
			break;
		cur = next;
		int keep = 0;
		for (size_t k = 0; k < n && !keep; k++)
			keep = key_eq(&want[k], &cur);
		if (!keep) {
			bpf_map_delete_elem(b->rules_fd, &cur);
			prev = NULL; /* restart iteration after a delete */
		} else {
			prev = &cur;
		}
	}
	free(want);
	free(dec);
	return r;
}

void hg_bpf_close(struct hg_bpf *b)
{
	for (int i = 0; i < b->nlinks; i++)
		bpf_link__destroy(b->links[i]);
	b->nlinks = 0;
	ring_buffer__free(b->rb);
	b->rb = NULL;
	bpf_object__close(b->obj);
	b->obj = NULL;
}

int hg_bpf_fd(struct hg_bpf *b)
{
	return ring_buffer__epoll_fd(b->rb);
}

void hg_bpf_consume(struct hg_bpf *b)
{
	ring_buffer__consume(b->rb);
}
