// Path identity, time conversion and enum names
#define _GNU_SOURCE
#include "util.h"
#include "homed_abi_user.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int hg_mountinfo_dev(const char *mi, uint64_t mnt_id, uint64_t *kdev)
{
	const char *line = mi;
	while (line && *line) {
		unsigned long long id, parent;
		unsigned int maj, min;
		if (sscanf(line, "%llu %llu %u:%u", &id, &parent, &maj, &min) == 4 && id == mnt_id) {
			*kdev = ((uint64_t)maj << 20) | min;
			return 0;
		}
		line = strchr(line, '\n');
		if (line)
			line++;
	}
	return -ENOENT;
}

static char *read_all(const char *path)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return NULL;
	size_t cap = 65536, len = 0;
	char *buf = malloc(cap);
	while (buf) {
		ssize_t r = read(fd, buf + len, cap - len - 1);
		if (r <= 0)
			break;
		len += r;
		if (cap - len < 4096) {
			char *nb = realloc(buf, cap * 2);
			if (!nb) {
				free(buf);
				buf = NULL;
				break;
			}
			buf = nb;
			cap *= 2;
		}
	}
	close(fd);
	if (buf)
		buf[len] = 0;
	return buf;
}

int hg_path_ident(const char *path, uint64_t *kdev, uint64_t *ino)
{
	struct statx st;
	if (statx(AT_FDCWD, path, 0, STATX_INO | STATX_MNT_ID, &st) < 0)
		return -errno;
	if (!(st.stx_mask & STATX_MNT_ID))
		return -ENOTSUP;
	char *mi = read_all("/proc/self/mountinfo");
	if (!mi)
		return -EIO;
	int r = hg_mountinfo_dev(mi, st.stx_mnt_id, kdev);
	free(mi);
	*ino = st.stx_ino;
	return r;
}

uint64_t hg_now_usec(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

uint64_t hg_boot_to_realtime_usec(uint64_t boot_ns)
{
	struct timespec b;
	clock_gettime(CLOCK_BOOTTIME, &b);
	uint64_t now_boot = (uint64_t)b.tv_sec * 1000000000ull + b.tv_nsec;
	uint64_t now = hg_now_usec();
	uint64_t ago = now_boot > boot_ns ? (now_boot - boot_ns) / 1000 : 0;
	return now > ago ? now - ago : now;
}

void hg_strlcpy(char *dst, const char *src, size_t n)
{
	if (!n)
		return;
	size_t l = strnlen(src, n - 1);
	memcpy(dst, src, l);
	dst[l] = 0;
}

char *hg_trim(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	char *e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1]))
		*--e = 0;
	return s;
}

int hg_random_id(char *out, size_t n)
{
	unsigned char b[4];
	if (n < 9 || getrandom(b, sizeof(b), 0) != sizeof(b))
		return -EIO;
	snprintf(out, n, "%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
	return 0;
}

const char *hg_mode_str(int mode)
{
	switch (mode) {
	case HG_MODE_OFF: return "off";
	case HG_MODE_AUDIT: return "audit";
	case HG_MODE_ENFORCE: return "enforce";
	}
	return "?";
}

int hg_mode_parse(const char *s)
{
	if (!strcmp(s, "off"))
		return HG_MODE_OFF;
	if (!strcmp(s, "audit"))
		return HG_MODE_AUDIT;
	if (!strcmp(s, "enforce"))
		return HG_MODE_ENFORCE;
	return -EINVAL;
}

const char *hg_op_str(int op)
{
	static const char *names[] = {"?", "mkdir", "create", "mknod", "symlink", "link", "rename"};
	return op > 0 && op <= HG_OP_RENAME ? names[op] : "?";
}

const char *hg_verdict_str(int v)
{
	switch (v) {
	case HG_V_ALLOWED: return "allowed";
	case HG_V_DENIED: return "denied";
	case HG_V_WOULD_DENY: return "would-deny";
	}
	return "?";
}

void hg_utf8_sanitize(char *s)
{
	unsigned char *p = (unsigned char *)s;
	while (*p) {
		int n = 0;
		if (*p < 0x20 || *p == 0x7f) {
			*p++ = '?';
			continue;
		}
		if (*p < 0x80)
			n = 0;
		else if ((*p & 0xe0) == 0xc0 && *p >= 0xc2)
			n = 1;
		else if ((*p & 0xf0) == 0xe0)
			n = 2;
		else if ((*p & 0xf8) == 0xf0 && *p <= 0xf4)
			n = 3;
		else {
			*p++ = '?';
			continue;
		}
		int ok = 1;
		for (int i = 1; i <= n; i++)
			if ((p[i] & 0xc0) != 0x80) {
				ok = 0;
				break;
			}
		if (ok && n == 2) {
			unsigned cp = ((p[0] & 0x0f) << 12) | ((p[1] & 0x3f) << 6);
			ok = cp >= 0x800 && (cp < 0xd800 || cp > 0xdfff);
		}
		if (ok && n == 3) {
			unsigned cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3f) << 12);
			ok = cp >= 0x10000 && cp <= 0x10ffff;
		}
		if (!ok) {
			*p++ = '?';
			continue;
		}
		p += n + 1;
	}
}
