// Recursive descent JSON parser with a depth limit
#include "json.h"

#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 16

struct parser {
	const char *p;
};

static void skip_ws(struct parser *ps)
{
	while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r')
		ps->p++;
}

static void put_utf8(char **o, unsigned cp)
{
	if (cp < 0x80) {
		*(*o)++ = cp;
	} else if (cp < 0x800) {
		*(*o)++ = 0xc0 | (cp >> 6);
		*(*o)++ = 0x80 | (cp & 0x3f);
	} else {
		*(*o)++ = 0xe0 | (cp >> 12);
		*(*o)++ = 0x80 | ((cp >> 6) & 0x3f);
		*(*o)++ = 0x80 | (cp & 0x3f);
	}
}

static char *parse_string(struct parser *ps)
{
	if (*ps->p != '"')
		return NULL;
	ps->p++;
	const char *s = ps->p;
	size_t cap = 1;
	while (*s && *s != '"') {
		if (*s == '\\' && s[1])
			s++;
		s++;
		cap += 3;
	}
	if (*s != '"')
		return NULL;
	char *out = malloc(cap), *o = out;
	if (!out)
		return NULL;
	while (*ps->p != '"') {
		char c = *ps->p++;
		if (c != '\\') {
			*o++ = c;
			continue;
		}
		c = *ps->p++;
		switch (c) {
		case 'n': *o++ = '\n'; break;
		case 't': *o++ = '\t'; break;
		case 'r': *o++ = '\r'; break;
		case 'b': *o++ = '\b'; break;
		case 'f': *o++ = '\f'; break;
		case 'u': {
			unsigned cp = 0;
			for (int i = 0; i < 4; i++) {
				char h = *ps->p++;
				cp <<= 4;
				if (h >= '0' && h <= '9')
					cp |= h - '0';
				else if (h >= 'a' && h <= 'f')
					cp |= h - 'a' + 10;
				else if (h >= 'A' && h <= 'F')
					cp |= h - 'A' + 10;
				else {
					free(out);
					return NULL;
				}
			}
			if (cp == 0) {
				free(out);
				return NULL;
			}
			put_utf8(&o, cp);
			break;
		}
		default: *o++ = c;
		}
	}
	ps->p++;
	*o = 0;
	return out;
}

static struct hg_json *parse_value(struct parser *ps, int depth);

static struct hg_json *parse_container(struct parser *ps, int depth, int obj)
{
	struct hg_json *j = calloc(1, sizeof(*j)), **tail;
	if (!j)
		return NULL;
	j->type = obj ? HJ_OBJ : HJ_ARR;
	tail = &j->child;
	ps->p++;
	skip_ws(ps);
	if (*ps->p == (obj ? '}' : ']')) {
		ps->p++;
		return j;
	}
	for (;;) {
		char *key = NULL;
		skip_ws(ps);
		if (obj) {
			key = parse_string(ps);
			skip_ws(ps);
			if (!key || *ps->p != ':') {
				free(key);
				goto fail;
			}
			ps->p++;
		}
		struct hg_json *v = parse_value(ps, depth + 1);
		if (!v) {
			free(key);
			goto fail;
		}
		v->key = key;
		*tail = v;
		tail = &v->next;
		skip_ws(ps);
		if (*ps->p == ',') {
			ps->p++;
			continue;
		}
		if (*ps->p == (obj ? '}' : ']')) {
			ps->p++;
			return j;
		}
		goto fail;
	}
fail:
	hg_json_free(j);
	return NULL;
}

static struct hg_json *parse_value(struct parser *ps, int depth)
{
	if (depth > MAX_DEPTH)
		return NULL;
	skip_ws(ps);
	char c = *ps->p;
	if (c == '{' || c == '[')
		return parse_container(ps, depth, c == '{');
	struct hg_json *j = calloc(1, sizeof(*j));
	if (!j)
		return NULL;
	if (c == '"') {
		j->type = HJ_STR;
		j->str = parse_string(ps);
		if (!j->str)
			goto fail;
	} else if (!strncmp(ps->p, "true", 4) || !strncmp(ps->p, "false", 5)) {
		j->type = HJ_BOOL;
		j->boolean = c == 't';
		ps->p += j->boolean ? 4 : 5;
	} else if (!strncmp(ps->p, "null", 4)) {
		ps->p += 4;
	} else {
		char *end;
		j->type = HJ_NUM;
		j->num = strtod(ps->p, &end);
		if (end == ps->p)
			goto fail;
		ps->p = end;
	}
	return j;
fail:
	free(j);
	return NULL;
}

struct hg_json *hg_json_parse(const char *text)
{
	struct parser ps = {text};
	struct hg_json *j = parse_value(&ps, 0);
	skip_ws(&ps);
	if (j && *ps.p) {
		hg_json_free(j);
		return NULL;
	}
	return j;
}

void hg_json_free(struct hg_json *j)
{
	while (j) {
		struct hg_json *n = j->next;
		hg_json_free(j->child);
		free(j->key);
		free(j->str);
		free(j);
		j = n;
	}
}

const struct hg_json *hg_json_get(const struct hg_json *obj, const char *key)
{
	if (!obj || obj->type != HJ_OBJ)
		return NULL;
	for (const struct hg_json *c = obj->child; c; c = c->next)
		if (c->key && !strcmp(c->key, key))
			return c;
	return NULL;
}

const char *hg_json_str(const struct hg_json *obj, const char *key)
{
	const struct hg_json *v = hg_json_get(obj, key);
	return v && v->type == HJ_STR ? v->str : NULL;
}

void hg_json_write_str(FILE *f, const char *s)
{
	fputc('"', f);
	for (; *s; s++) {
		unsigned char c = *s;
		if (c == '"' || c == '\\')
			fprintf(f, "\\%c", c);
		else if (c < 0x20)
			fprintf(f, "\\u%04x", c);
		else
			fputc(c, f);
	}
	fputc('"', f);
}
