/* Shared layout between the BPF program and the daemon */
#ifndef HOMED_ABI_H
#define HOMED_ABI_H

#define HG_NAME_MAX 256
#define HG_EXACT_MAX 64 /* exact-match names must be shorter than this */
#define HG_PREFIX_MAX 32
#define HG_PLEN_EXACT 0xffff
#define HG_COMM_LEN 16
#define HG_EXE_NAME_LEN 64
#define HG_MAX_RULE_KEYS 8192

enum hg_mode { HG_MODE_OFF = 0, HG_MODE_AUDIT = 1, HG_MODE_ENFORCE = 2 };

enum hg_op {
	HG_OP_MKDIR = 1,
	HG_OP_CREATE = 2, /* path_mknod with a regular file mode (O_CREAT) */
	HG_OP_MKNOD = 3,
	HG_OP_SYMLINK = 4,
	HG_OP_LINK = 5,
	HG_OP_RENAME = 6,
};

enum hg_decision { HG_DEC_NONE = 0, HG_DEC_ALLOW = 1, HG_DEC_DENY = 2 };

enum hg_verdict {
	HG_V_ALLOWED = 1,	 /* an allow rule matched */
	HG_V_DENIED = 2,	 /* blocked in enforce */
	HG_V_WOULD_DENY = 3, /* audit; no allow rule or a deny rule matched */
};

/* Index 0 of the config array map */
struct hg_target {
	__u64 dev; /* kernel dev_t of the superblock: major << 20 | minor */
	__u64 ino;
	__u32 mode;
	__u32 pad;
};

/* dev = ino = 0 means any executable; plen 0 any name, HG_PLEN_EXACT exact */
struct hg_rule_key {
	__u64 exe_dev;
	__u64 exe_ino;
	__u32 plen;
	__u32 pad;
	char name[HG_EXACT_MAX];
};

struct hg_rule_val {
	__u32 decision;
};

struct hg_event {
	__u64 boot_ns;
	__u64 exe_dev;
	__u64 exe_ino;
	__u32 pid; /* thread group id */
	__u32 uid;
	__u32 op;
	__u32 verdict;
	__u32 mode; /* file mode argument for create/mknod */
	__u32 pad;
	char comm[HG_COMM_LEN];
	char exe_name[HG_EXE_NAME_LEN];
	char name[HG_NAME_MAX];
};

#endif
