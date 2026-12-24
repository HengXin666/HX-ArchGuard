/* Loading the LSM programs and keeping their maps in sync */
#ifndef HG_BPFCTL_H
#define HG_BPFCTL_H

#include "rules.h"
#include <bpf/libbpf.h>

#define HG_NPROGS 5

struct hg_bpf {
	struct bpf_object *obj;
	struct bpf_link *links[HG_NPROGS];
	int nlinks;
	int target_fd, rules_fd;
	struct ring_buffer *rb;
};

int hg_bpf_open(struct hg_bpf *b, ring_buffer_sample_fn cb, void *ctx, char *err, int errlen);
int hg_bpf_set_target(struct hg_bpf *b, uint64_t dev, uint64_t ino, int mode);
int hg_bpf_sync_rules(struct hg_bpf *b, const struct hg_rules *rs);
/* Event source for the loop, and draining it into the sample callback */
int hg_bpf_fd(struct hg_bpf *b);
void hg_bpf_consume(struct hg_bpf *b);
/* Detaches every link; the programs stop affecting anything */
void hg_bpf_close(struct hg_bpf *b);

#endif
