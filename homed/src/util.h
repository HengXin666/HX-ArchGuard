/* Small helpers shared by the daemon, CLI and tests */
#ifndef HG_UTIL_H
#define HG_UTIL_H

#include <stddef.h>
#include <stdint.h>

/* Kernel-internal dev_t (superblock s_dev) and inode of a path, via statx + mountinfo */
int hg_path_ident(const char *path, uint64_t *kdev, uint64_t *ino);
/* Parse "major:minor" for the given mount id out of a mountinfo text */
int hg_mountinfo_dev(const char *mountinfo, uint64_t mnt_id, uint64_t *kdev);
uint64_t hg_boot_to_realtime_usec(uint64_t boot_ns);
uint64_t hg_now_usec(void);
/* Copy with truncation; always NUL terminates */
void hg_strlcpy(char *dst, const char *src, size_t n);
/* Trim spaces in place, returns start */
char *hg_trim(char *s);
/* Replaces invalid UTF-8 and control bytes with ? so D-Bus accepts the string */
void hg_utf8_sanitize(char *s);
int hg_random_id(char *out, size_t n);
const char *hg_mode_str(int mode);
int hg_mode_parse(const char *s);
const char *hg_op_str(int op);
const char *hg_verdict_str(int v);

#endif
