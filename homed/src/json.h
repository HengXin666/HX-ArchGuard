/* Minimal JSON reader and string escaper for the rules file */
#ifndef HG_JSON_H
#define HG_JSON_H

#include <stdio.h>

enum hg_json_type { HJ_NULL, HJ_BOOL, HJ_NUM, HJ_STR, HJ_ARR, HJ_OBJ };

struct hg_json {
	enum hg_json_type type;
	char *key; /* member name when inside an object */
	char *str;
	double num;
	int boolean;
	struct hg_json *child; /* first element or member */
	struct hg_json *next;
};

struct hg_json *hg_json_parse(const char *text);
void hg_json_free(struct hg_json *j);
const struct hg_json *hg_json_get(const struct hg_json *obj, const char *key);
const char *hg_json_str(const struct hg_json *obj, const char *key);
void hg_json_write_str(FILE *f, const char *s);

#endif
