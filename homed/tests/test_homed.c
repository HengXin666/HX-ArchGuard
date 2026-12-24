// Unit tests for rule encoding, verdict model, rules file and config parsing
#include "config.h"
#include "json.h"
#include "rules.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures, checks;
#define CHECK(c)                                                                                   \
	do {                                                                                           \
		checks++;                                                                                  \
		if (!(c)) {                                                                                \
			failures++;                                                                            \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);                  \
		}                                                                                          \
	} while (0)

/* Fake identities: /usr/bin/a -> (5, 100), /usr/bin/b -> (5, 200), others missing */
static uint64_t fake_a_ino = 100;
static int fake_ident(const char *path, uint64_t *dev, uint64_t *ino)
{
	*dev = 5;
	if (!strcmp(path, "/usr/bin/a"))
		*ino = fake_a_ino;
	else if (!strcmp(path, "/usr/bin/b"))
		*ino = 200;
	else
		return -ENOENT;
	return 0;
}

static void test_pattern(void)
{
	uint32_t plen;
	char name[HG_EXACT_MAX];
	CHECK(hg_pattern_encode("*", &plen, name) == 0 && plen == 0);
	CHECK(hg_pattern_encode(".cache*", &plen, name) == 0 && !memcmp(name, ".cache", 6) && !name[6]);
	CHECK(hg_pattern_encode("Downloads", &plen, name) == 0 && plen == HG_PLEN_EXACT);
	CHECK(hg_pattern_encode("", &plen, name) < 0);
	CHECK(hg_pattern_encode("a/b", &plen, name) < 0);
	CHECK(hg_pattern_encode("a*b", &plen, name) < 0);
	CHECK(hg_pattern_encode("**", &plen, name) < 0);
	CHECK(hg_pattern_encode("..", &plen, name) < 0);
	char longp[40];
	memset(longp, 'x', 33);
	longp[33] = '*';
	longp[34] = 0;
	CHECK(hg_pattern_encode(longp, &plen, name) < 0);
	longp[32] = '*';
	longp[33] = 0;
	CHECK(hg_pattern_encode(longp, &plen, name) == 0 && plen == 32);
	char longe[70];
	memset(longe, 'y', 64);
	longe[64] = 0;
	CHECK(hg_pattern_encode(longe, &plen, name) < 0);
	longe[63] = 0;
	CHECK(hg_pattern_encode(longe, &plen, name) == 0);
}

static void test_decide(void)
{
	struct hg_rules rs = {0};
	struct hg_rule *r;
	char err[256];

	CHECK(hg_decide(&rs, 5, 100, "foo", HG_MODE_AUDIT) == HG_V_WOULD_DENY);
	CHECK(hg_decide(&rs, 5, 100, "foo", HG_MODE_ENFORCE) == HG_V_DENIED);

	CHECK(hg_rules_add(&rs, "/usr/bin/a", ".a*", HG_DEC_ALLOW, fake_ident, err, sizeof(err), &r) ==
		  0);
	CHECK(hg_decide(&rs, 5, 100, ".abc", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 5, 100, ".a", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 5, 100, ".", HG_MODE_ENFORCE) == HG_V_DENIED);
	CHECK(hg_decide(&rs, 5, 200, ".abc", HG_MODE_ENFORCE) == HG_V_DENIED);

	CHECK(hg_rules_add(&rs, "*", "Downloads", HG_DEC_ALLOW, fake_ident, err, sizeof(err), &r) == 0);
	CHECK(hg_decide(&rs, 5, 200, "Downloads", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 5, 200, "Downloads2", HG_MODE_ENFORCE) == HG_V_DENIED);

	/* deny beats allow */
	CHECK(hg_rules_add(&rs, "/usr/bin/a", ".abad", HG_DEC_DENY, fake_ident, err, sizeof(err), &r) ==
		  0);
	CHECK(hg_decide(&rs, 5, 100, ".abad", HG_MODE_ENFORCE) == HG_V_DENIED);
	CHECK(hg_decide(&rs, 5, 100, ".abad", HG_MODE_AUDIT) == HG_V_WOULD_DENY);
	CHECK(hg_decide(&rs, 5, 100, ".abadx", HG_MODE_ENFORCE) == HG_V_ALLOWED);

	/* updating the same exe + pattern keeps one rule */
	size_t n = rs.n;
	char id[16];
	strcpy(id, r->id);
	CHECK(hg_rules_add(&rs, "/usr/bin/a", ".abad", HG_DEC_ALLOW, fake_ident, err, sizeof(err),
					   &r) == 0);
	CHECK(rs.n == n && !strcmp(r->id, id));
	CHECK(hg_decide(&rs, 5, 100, ".abad", HG_MODE_ENFORCE) == HG_V_ALLOWED);

	CHECK(hg_rules_add(&rs, "/usr/bin/missing", "x", HG_DEC_ALLOW, fake_ident, err, sizeof(err),
					   &r) < 0);
	CHECK(hg_rules_add(&rs, "relative", "x", HG_DEC_ALLOW, fake_ident, err, sizeof(err), &r) < 0);

	/* upgrade: new inode is learned, old kept */
	fake_a_ino = 101;
	CHECK(hg_rules_refresh(&rs, fake_ident) == 1);
	CHECK(hg_decide(&rs, 5, 101, ".abc", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 5, 100, ".abc", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_rules_refresh(&rs, fake_ident) == 0);
	fake_a_ino = 100;

	/* long names: exact only below 64 bytes, prefix still matches */
	char longn[200];
	memset(longn, 'z', 150);
	longn[150] = 0;
	CHECK(hg_rules_add(&rs, "*", "zzz*", HG_DEC_ALLOW, fake_ident, err, sizeof(err), &r) == 0);
	CHECK(hg_decide(&rs, 9, 9, longn, HG_MODE_ENFORCE) == HG_V_ALLOWED);

	CHECK(hg_rules_remove(&rs, r->id) == 0);
	CHECK(hg_decide(&rs, 9, 9, longn, HG_MODE_ENFORCE) == HG_V_DENIED);
	CHECK(hg_rules_remove(&rs, "nope") == -ENOENT);

	CHECK(hg_rules_add(&rs, "*", "*", HG_DEC_ALLOW, fake_ident, err, sizeof(err), &r) == 0);
	CHECK(hg_decide(&rs, 9, 9, "anything", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	hg_rules_free(&rs);
}

static void test_rules_file(void)
{
	char path[] = "/tmp/hg-test-rules-XXXXXX";
	int fd = mkstemp(path);
	CHECK(fd >= 0);
	close(fd);
	struct hg_rules rs = {0}, back = {0};
	struct hg_rule *r;
	char err[256];
	CHECK(hg_rules_add(&rs, "/usr/bin/a", "we\"ird\\name", HG_DEC_ALLOW, fake_ident, err,
					   sizeof(err), &r) == 0);
	CHECK(hg_rules_add(&rs, "*", "名前*", HG_DEC_DENY, fake_ident, err, sizeof(err), &r) == 0);
	CHECK(hg_rules_save(&rs, path) == 0);
	CHECK(hg_rules_load(&back, path, err, sizeof(err)) == 0);
	CHECK(back.n == 2);
	CHECK(back.n == 2 && !strcmp(back.v[0].pattern, "we\"ird\\name") &&
		  back.v[0].decision == HG_DEC_ALLOW);
	CHECK(back.n == 2 && !strcmp(back.v[1].pattern, "名前*") && back.v[1].decision == HG_DEC_DENY);
	CHECK(back.n == 2 && !strcmp(back.v[0].id, rs.v[0].id));
	hg_rules_free(&back);

	FILE *f = fopen(path, "w");
	fputs("{\"rules\": [{\"id\": \"x\", \"exe\": \"rel\", \"pattern\": \"a\", \"decision\": "
		  "\"allow\"}]}",
		  f);
	fclose(f);
	CHECK(hg_rules_load(&back, path, err, sizeof(err)) < 0);
	hg_rules_free(&back);
	f = fopen(path, "w");
	fputs("{\"rules\": [", f);
	fclose(f);
	CHECK(hg_rules_load(&back, path, err, sizeof(err)) < 0);
	hg_rules_free(&back);
	unlink(path);
	CHECK(hg_rules_load(&back, path, err, sizeof(err)) == 0 && back.n == 0);
	hg_rules_free(&rs);
}

static void test_json(void)
{
	struct hg_json *j =
		hg_json_parse("{\"a\": [1, true, null, \"x\\u00e9\"], \"b\": {\"c\": \"d\"}}");
	CHECK(j != NULL);
	const struct hg_json *a = hg_json_get(j, "a");
	CHECK(a && a->type == HJ_ARR && a->child && a->child->num == 1);
	CHECK(a && !strcmp(a->child->next->next->next->str, "x\xc3\xa9"));
	CHECK(!strcmp(hg_json_str(hg_json_get(j, "b"), "c"), "d"));
	hg_json_free(j);
	CHECK(hg_json_parse("{\"a\": }") == NULL);
	CHECK(hg_json_parse("[1, 2") == NULL);
	CHECK(hg_json_parse("\"\\u0000\"") == NULL);
	CHECK(hg_json_parse("[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]") == NULL);
}

static void test_config(void)
{
	struct hg_config c;
	char err[256];
	hg_config_defaults(&c);
	CHECK(c.mode == HG_MODE_AUDIT && !strcmp(c.rules, HG_DEFAULT_RULES));
	CHECK(hg_config_parse(&c, "# comment\nuser = hx\n\nmode=enforce # trailing\n", err,
						  sizeof(err)) == 0);
	CHECK(!strcmp(c.user, "hx") && c.mode == HG_MODE_ENFORCE);
	hg_config_defaults(&c);
	CHECK(hg_config_parse(&c, "target = /tmp/x\nrules=/tmp/r.json\n", err, sizeof(err)) == 0);
	CHECK(hg_config_resolve_target(&c, err, sizeof(err)) == 0 && !strcmp(c.target, "/tmp/x"));
	CHECK(hg_config_parse(&c, "mode = strict\n", err, sizeof(err)) < 0);
	CHECK(hg_config_parse(&c, "home = relative\n", err, sizeof(err)) < 0);
	CHECK(hg_config_parse(&c, "bogus = 1\n", err, sizeof(err)) < 0);
	CHECK(hg_config_parse(&c, "novalue\n", err, sizeof(err)) < 0);
	hg_config_defaults(&c);
	CHECK(hg_config_resolve_target(&c, err, sizeof(err)) < 0);
	CHECK(hg_config_parse(&c, "user = root\n", err, sizeof(err)) == 0);
	CHECK(hg_config_resolve_target(&c, err, sizeof(err)) == 0 && c.target[0] == '/');
}

/* The shipped default whitelist loads with its extra note fields and allows the known temp writers
 */
static void test_whitelist(void)
{
	struct hg_rules rs = {0};
	char err[256] = "";
	CHECK(hg_rules_load(&rs, HG_WHITELIST, err, sizeof(err)) == 0);
	CHECK(rs.n >= 10);
	hg_rules_refresh(&rs, fake_ident);
	CHECK(hg_decide(&rs, 7, 7, ".claude.json.tmp.1.2", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 7, 7, ".steampid", HG_MODE_ENFORCE) == HG_V_ALLOWED);
	CHECK(hg_decide(&rs, 7, 7, ".foo", HG_MODE_ENFORCE) == HG_V_DENIED);
	hg_rules_free(&rs);
}

static void test_util(void)
{
	const char *mi = "22 1 0:21 / /proc rw - proc proc rw\n"
					 "35 1 0:32 / / rw - btrfs /dev/nvme0n1p2 rw\n"
					 "40 35 259:3 / /boot rw - vfat /dev/nvme0n1p1 rw\n";
	uint64_t dev;
	CHECK(hg_mountinfo_dev(mi, 35, &dev) == 0 && dev == 32);
	CHECK(hg_mountinfo_dev(mi, 40, &dev) == 0 && dev == ((259ull << 20) | 3));
	CHECK(hg_mountinfo_dev(mi, 99, &dev) < 0);
	char s[] = "ok\n\xff\xc3\xa9\xe2\x82";
	hg_utf8_sanitize(s);
	CHECK(!strcmp(s, "ok??\xc3\xa9??"));
	CHECK(hg_mode_parse("audit") == HG_MODE_AUDIT && hg_mode_parse("x") < 0);
	char id[16];
	CHECK(hg_random_id(id, sizeof(id)) == 0 && strlen(id) == 8);
}

int main(void)
{
	test_pattern();
	test_decide();
	test_rules_file();
	test_json();
	test_config();
	test_util();
	test_whitelist();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
