// bpfctl.c stand-in without a kernel: "op name exe" lines on the HG_FAKE_EVENTS fifo become events
// whose verdict comes from the userspace rule model and the mode last set
#define _GNU_SOURCE
#include "bpfctl.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct {
	ring_buffer_sample_fn cb;
	void *ctx;
	const struct hg_rules *rules;
	int mode, fd;
	char buf[4096];
	size_t len;
} F = {.fd = -1};

static int op_parse(const char *s)
{
	for (int op = HG_OP_MKDIR; op <= HG_OP_RENAME; op++)
		if (!strcmp(hg_op_str(op), s))
			return op;
	return -1;
}

int hg_bpf_open(struct hg_bpf *b, ring_buffer_sample_fn cb, void *ctx, char *err, int errlen)
{
	const char *path = getenv("HG_FAKE_EVENTS");
	memset(b, 0, sizeof(*b));
	F.fd = path ? open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC) : -1;
	if (F.fd < 0) {
		snprintf(err, errlen, "HG_FAKE_EVENTS must name a fifo");
		return -EINVAL;
	}
	F.cb = cb;
	F.ctx = ctx;
	return 0;
}

int hg_bpf_set_target(struct hg_bpf *b, uint64_t dev, uint64_t ino, int mode)
{
	F.mode = mode;
	return 0;
}

int hg_bpf_sync_rules(struct hg_bpf *b, const struct hg_rules *rs)
{
	F.rules = rs;
	return 0;
}

int hg_bpf_fd(struct hg_bpf *b)
{
	return F.fd;
}

static void inject(char *line)
{
	char *save = NULL, *op = strtok_r(line, " ", &save), *name = strtok_r(NULL, " ", &save);
	char *exe = strtok_r(NULL, " ", &save);
	struct hg_event ev = {0};
	if (!op || !name || !exe || op_parse(op) < 0 || F.mode == HG_MODE_OFF)
		return;
	uint64_t dev, ino;
	ev.op = op_parse(op);
	if (hg_path_ident(exe, &dev, &ino) < 0)
		return;
	ev.exe_dev = dev;
	ev.exe_ino = ino;
	const char *base = strrchr(exe, '/');
	hg_strlcpy(ev.exe_name, base ? base + 1 : exe, sizeof(ev.exe_name));
	hg_strlcpy(ev.comm, ev.exe_name, sizeof(ev.comm));
	hg_strlcpy(ev.name, name, sizeof(ev.name));
	ev.uid = getuid();
	ev.verdict = hg_decide(F.rules, dev, ino, name, F.mode);
	F.cb(F.ctx, &ev, sizeof(ev));
}

void hg_bpf_consume(struct hg_bpf *b)
{
	ssize_t n;
	while ((n = read(F.fd, F.buf + F.len, sizeof(F.buf) - 1 - F.len)) > 0) {
		F.len += n;
		F.buf[F.len] = 0;
		char *nl;
		while ((nl = strchr(F.buf, '\n'))) {
			*nl = 0;
			inject(F.buf);
			F.len -= nl + 1 - F.buf;
			memmove(F.buf, nl + 1, F.len + 1);
		}
		if (F.len == sizeof(F.buf) - 1)
			F.len = 0;
	}
}

void hg_bpf_close(struct hg_bpf *b)
{
	if (F.fd >= 0)
		close(F.fd);
	F.fd = -1;
}
