// key = value config file with # comments
#include "config.h"
#include "homed_abi_user.h"
#include "util.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void hg_config_defaults(struct hg_config *c)
{
	memset(c, 0, sizeof(*c));
	c->mode = HG_MODE_AUDIT;
	hg_strlcpy(c->rules, HG_DEFAULT_RULES, sizeof(c->rules));
}

static int set_path(char *dst, const char *v, const char *key, char *err, int errlen)
{
	if (v[0] != '/' || strlen(v) >= PATH_MAX) {
		snprintf(err, errlen, "%s must be an absolute path", key);
		return -EINVAL;
	}
	hg_strlcpy(dst, v, PATH_MAX);
	return 0;
}

int hg_config_parse(struct hg_config *c, const char *text, char *err, int errlen)
{
	char *copy = strdup(text), *save = NULL;
	int lineno = 0, r = 0;
	if (!copy)
		return -ENOMEM;
	for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		lineno++;
		char *hash = strchr(line, '#');
		if (hash)
			*hash = 0;
		char *s = hg_trim(line);
		if (!*s)
			continue;
		char *eq = strchr(s, '=');
		if (!eq) {
			snprintf(err, errlen, "line %d: expected key = value", lineno);
			r = -EINVAL;
			break;
		}
		*eq = 0;
		char *k = hg_trim(s), *v = hg_trim(eq + 1);
		if (!strcmp(k, "user")) {
			if (!*v || strlen(v) >= sizeof(c->user)) {
				snprintf(err, errlen, "line %d: bad user", lineno);
				r = -EINVAL;
				break;
			}
			hg_strlcpy(c->user, v, sizeof(c->user));
		} else if (!strcmp(k, "home")) {
			r = set_path(c->home, v, k, err, errlen);
		} else if (!strcmp(k, "target")) {
			r = set_path(c->target, v, k, err, errlen);
		} else if (!strcmp(k, "rules")) {
			r = set_path(c->rules, v, k, err, errlen);
		} else if (!strcmp(k, "mode")) {
			int m = hg_mode_parse(v);
			if (m < 0) {
				snprintf(err, errlen, "line %d: mode must be off, audit or enforce", lineno);
				r = -EINVAL;
			} else {
				c->mode = m;
			}
		} else {
			snprintf(err, errlen, "line %d: unknown key %s", lineno, k);
			r = -EINVAL;
		}
		if (r)
			break;
	}
	free(copy);
	return r;
}

int hg_config_load(struct hg_config *c, const char *path, char *err, int errlen)
{
	FILE *f = fopen(path, "re");
	if (!f) {
		snprintf(err, errlen, "cannot open %s: %s", path, strerror(errno));
		return -errno;
	}
	char buf[16384];
	size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	return hg_config_parse(c, buf, err, errlen);
}

int hg_config_resolve_target(struct hg_config *c, char *err, int errlen)
{
	if (c->target[0])
		return 0;
	if (c->home[0]) {
		hg_strlcpy(c->target, c->home, sizeof(c->target));
		return 0;
	}
	if (!c->user[0]) {
		snprintf(err, errlen, "config needs user, home or target");
		return -EINVAL;
	}
	struct passwd *pw = getpwnam(c->user);
	if (!pw || !pw->pw_dir || pw->pw_dir[0] != '/') {
		snprintf(err, errlen, "unknown user %s", c->user);
		return -ENOENT;
	}
	hg_strlcpy(c->target, pw->pw_dir, sizeof(c->target));
	hg_strlcpy(c->home, pw->pw_dir, sizeof(c->home));
	return 0;
}
