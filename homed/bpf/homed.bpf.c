// BPF LSM hooks that report and optionally deny new entries in one directory
#include "vmlinux_min.h"
#include <linux/bpf.h>
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>
#include <bpf/bpf_core_read.h>

#include "../src/homed_abi.h"

#define EACCES 13
#define S_IFMT 00170000
#define S_IFREG 0100000

char LICENSE[] SEC("license") = "GPL";

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, 1);
	__type(key, __u32);
	__type(value, struct hg_target);
} hg_target SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_HASH);
	__uint(max_entries, HG_MAX_RULE_KEYS);
	__type(key, struct hg_rule_key);
	__type(value, struct hg_rule_val);
} hg_rules SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, 1);
	__type(key, __u32);
	__type(value, struct hg_event);
} hg_scratch SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, 1);
	__type(key, __u32);
	__type(value, struct hg_rule_key);
} hg_keybuf SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_RINGBUF);
	__uint(max_entries, 1 << 20);
} hg_events SEC(".maps");

static __always_inline struct hg_target *active_target(const struct path *dir)
{
	__u32 zero = 0;
	struct hg_target *t = bpf_map_lookup_elem(&hg_target, &zero);
	if (!t || t->mode == HG_MODE_OFF || t->ino == 0)
		return 0;
	struct inode *ino = BPF_CORE_READ(dir, dentry, d_inode);
	if (!ino)
		return 0;
	if (BPF_CORE_READ(ino, i_ino) != t->ino)
		return 0;
	if ((__u64)BPF_CORE_READ(ino, i_sb, s_dev) != t->dev)
		return 0;
	return t;
}

/* Accumulates allow/deny bits from rules for one executable identity */
static __always_inline __u32 lookup_exe(struct hg_rule_key *k, __u64 dev, __u64 ino,
										const char *name, __u32 nlen)
{
	struct hg_rule_val *v;
	__u32 bits = 0;
	int i;

	k->exe_dev = dev;
	k->exe_ino = ino;
	k->pad = 0;
	for (i = 0; i < HG_EXACT_MAX; i++)
		k->name[i] = 0;

	k->plen = 0;
	v = bpf_map_lookup_elem(&hg_rules, k);
	if (v)
		bits |= v->decision;

	for (i = 0; i < HG_PREFIX_MAX; i++) {
		if ((__u32)i >= nlen)
			break;
		k->name[i] = name[i];
		k->plen = i + 1;
		v = bpf_map_lookup_elem(&hg_rules, k);
		if (v)
			bits |= v->decision;
	}

	if (nlen < HG_EXACT_MAX) {
		for (i = 0; i < HG_EXACT_MAX; i++)
			k->name[i] = (__u32)i < nlen ? name[i] : 0;
		k->plen = HG_PLEN_EXACT;
		v = bpf_map_lookup_elem(&hg_rules, k);
		if (v)
			bits |= v->decision;
	}
	return bits;
}

static __always_inline int handle(struct hg_target *t, struct dentry *dentry, __u32 op, __u32 fmode)
{
	__u32 zero = 0;
	struct hg_event *ev = bpf_map_lookup_elem(&hg_scratch, &zero);
	struct hg_rule_key *k = bpf_map_lookup_elem(&hg_keybuf, &zero);
	struct task_struct *task;
	struct file *exe;
	__u32 bits = 0, nlen = 0;
	long n;

	if (!ev || !k)
		return 0;

	task = bpf_get_current_task_btf();
	ev->boot_ns = bpf_ktime_get_boot_ns();
	ev->pid = bpf_get_current_pid_tgid() >> 32;
	ev->uid = (__u32)bpf_get_current_uid_gid();
	ev->op = op;
	ev->mode = fmode;
	ev->exe_dev = 0;
	ev->exe_ino = 0;
	ev->exe_name[0] = 0;
	bpf_get_current_comm(ev->comm, sizeof(ev->comm));

	exe = BPF_CORE_READ(task, mm, exe_file);
	if (exe) {
		ev->exe_ino = BPF_CORE_READ(exe, f_inode, i_ino);
		ev->exe_dev = BPF_CORE_READ(exe, f_inode, i_sb, s_dev);
		bpf_probe_read_kernel_str(ev->exe_name, sizeof(ev->exe_name),
								  BPF_CORE_READ(exe, f_path.dentry, d_name.name));
	}

	n = bpf_probe_read_kernel_str(ev->name, sizeof(ev->name), BPF_CORE_READ(dentry, d_name.name));
	if (n > 0)
		nlen = n - 1;

	if (exe)
		bits |= lookup_exe(k, ev->exe_dev, ev->exe_ino, ev->name, nlen);
	bits |= lookup_exe(k, 0, 0, ev->name, nlen);

	int deny;
	if (bits & HG_DEC_DENY)
		deny = 1;
	else if (bits & HG_DEC_ALLOW)
		deny = 0;
	else
		deny = 1;

	if (!deny)
		ev->verdict = HG_V_ALLOWED;
	else if (t->mode == HG_MODE_ENFORCE)
		ev->verdict = HG_V_DENIED;
	else
		ev->verdict = HG_V_WOULD_DENY;

	bpf_ringbuf_output(&hg_events, ev, sizeof(*ev), 0);
	return ev->verdict == HG_V_DENIED ? -EACCES : 0;
}

SEC("lsm/path_mkdir")
int BPF_PROG(hg_mkdir, const struct path *dir, struct dentry *dentry, umode_t mode, int ret)
{
	if (ret)
		return ret;
	struct hg_target *t = active_target(dir);
	return t ? handle(t, dentry, HG_OP_MKDIR, mode) : 0;
}

SEC("lsm/path_mknod")
int BPF_PROG(hg_mknod, const struct path *dir, struct dentry *dentry, umode_t mode,
			 unsigned int dev, int ret)
{
	if (ret)
		return ret;
	struct hg_target *t = active_target(dir);
	if (!t)
		return 0;
	__u32 op = (mode & S_IFMT) == S_IFREG || (mode & S_IFMT) == 0 ? HG_OP_CREATE : HG_OP_MKNOD;
	return handle(t, dentry, op, mode);
}

SEC("lsm/path_symlink")
int BPF_PROG(hg_symlink, const struct path *dir, struct dentry *dentry, const char *old_name,
			 int ret)
{
	if (ret)
		return ret;
	struct hg_target *t = active_target(dir);
	return t ? handle(t, dentry, HG_OP_SYMLINK, 0) : 0;
}

SEC("lsm/path_link")
int BPF_PROG(hg_link, struct dentry *old_dentry, const struct path *new_dir,
			 struct dentry *new_dentry, int ret)
{
	if (ret)
		return ret;
	struct hg_target *t = active_target(new_dir);
	return t ? handle(t, new_dentry, HG_OP_LINK, 0) : 0;
}

SEC("lsm/path_rename")
int BPF_PROG(hg_rename, const struct path *old_dir, struct dentry *old_dentry,
			 const struct path *new_dir, struct dentry *new_dentry, unsigned int flags, int ret)
{
	if (ret)
		return ret;
	/* Replacing an existing entry is not a creation */
	if (BPF_CORE_READ(new_dentry, d_inode))
		return 0;
	struct hg_target *t = active_target(new_dir);
	return t ? handle(t, new_dentry, HG_OP_RENAME, 0) : 0;
}
