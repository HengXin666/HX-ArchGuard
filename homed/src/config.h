/* homed.conf parsing */
#ifndef HG_CONFIG_H
#define HG_CONFIG_H

#include <limits.h>

#define HG_DEFAULT_CONF "/etc/hx-archguard/homed.conf"
#define HG_DEFAULT_RULES "/var/lib/hx-archguard/rules.json"

struct hg_config {
	char user[64];
	char home[PATH_MAX];   /* from passwd when empty */
	char target[PATH_MAX]; /* explicit directory; overrides user/home */
	char rules[PATH_MAX];
	int mode;
};

void hg_config_defaults(struct hg_config *c);
/* Parses text; on error returns -EINVAL and writes a message to err */
int hg_config_parse(struct hg_config *c, const char *text, char *err, int errlen);
int hg_config_load(struct hg_config *c, const char *path, char *err, int errlen);
/* Fills target from target, home or the user's passwd entry */
int hg_config_resolve_target(struct hg_config *c, char *err, int errlen);

#endif
