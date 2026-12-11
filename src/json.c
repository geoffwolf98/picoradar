/*
 * PicoRadar - small JSON helpers (no allocation, no recursion limit
 * worth worrying about for the APIs used here)
 * Licence: 0BSD (see COPYING).
 */
#include <stdlib.h>
#include <string.h>
#include "json.h"

static const char *ws(const char *s, const char *end)
{
	while (s < end && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n'))
		s++;
	return s;
}

static const char *skip_string(const char *s, const char *end)
{
	/* s at the opening quote */
	for (s++; s < end; s++) {
		if (*s == '\\')
			s++;
		else if (*s == '"')
			return s + 1;
	}
	return NULL;
}

const char *json_skip(const char *s, const char *end)
{
	int depth = 0;
	s = ws(s, end);
	if (s >= end)
		return NULL;
	if (*s == '"')
		return skip_string(s, end);
	if (*s != '{' && *s != '[') {
		while (s < end && *s != ',' && *s != '}' && *s != ']' && *s != ' ' &&
		       *s != '\r' && *s != '\n' && *s != '\t')
			s++;
		return s;
	}
	while (s < end) {
		if (*s == '"') {
			s = skip_string(s, end);
			if (!s)
				return NULL;
			continue;
		}
		if (*s == '{' || *s == '[')
			depth++;
		else if (*s == '}' || *s == ']') {
			if (--depth == 0)
				return s + 1;
		}
		s++;
	}
	return NULL;
}

static int type_of(const char *s)
{
	switch (*s) {
	case '"': return JT_STRING;
	case '{': return JT_OBJECT;
	case '[': return JT_ARRAY;
	case 't': return JT_TRUE;
	case 'f': return JT_FALSE;
	case 'n': return JT_NULL;
	default: return JT_NUMBER;
	}
}

static int hexval(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
	       c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
}

/* copy value text: strings unescaped (\uXXXX to UTF-8) */
static void copy_value(const char *s, const char *e, char *out, int outmax)
{
	int n = 0;
	if (outmax <= 0)
		return;
	if (*s == '"') {
		e--;	/* closing quote */
		for (s++; s < e && n < outmax - 1; s++) {
			char c = *s;
			if (c == '\\' && s + 1 < e) {
				c = *++s;
				if (c == 'n' || c == 'r' || c == 't')
					c = ' ';
				else if (c == 'u' && s + 4 < e) {
					unsigned u = (hexval(s[1]) << 12) | (hexval(s[2]) << 8) |
						     (hexval(s[3]) << 4) | hexval(s[4]);
					s += 4;
					if (u < 0x80) {
						c = (char)u;
					} else if (u < 0x800) {
						if (n + 2 >= outmax)
							break;
						out[n++] = (char)(0xc0 | (u >> 6));
						c = (char)(0x80 | (u & 0x3f));
					} else {
						if (n + 3 >= outmax)
							break;
						out[n++] = (char)(0xe0 | (u >> 12));
						out[n++] = (char)(0x80 | ((u >> 6) & 0x3f));
						c = (char)(0x80 | (u & 0x3f));
					}
				}
			}
			out[n++] = c;
		}
	} else {
		while (s < e && n < outmax - 1)
			out[n++] = *s++;
	}
	out[n] = 0;
}

/* find member key (len klen) in the object/array at s */
static const char *find_in(const char *s, const char *end, const char *key, int klen)
{
	s = ws(s, end);
	if (s >= end)
		return NULL;
	if (*s == '[') {
		int want = atoi(key), i = 0;
		s++;
		for (;;) {
			s = ws(s, end);
			if (s >= end || *s == ']')
				return NULL;
			if (i == want)
				return s;
			s = json_skip(s, end);
			if (!s)
				return NULL;
			s = ws(s, end);
			if (s < end && *s == ',')
				s++;
			i++;
		}
	}
	if (*s != '{')
		return NULL;
	s++;
	for (;;) {
		const char *k, *ke;
		s = ws(s, end);
		if (s >= end || *s != '"')
			return NULL;
		k = s + 1;
		ke = skip_string(s, end);
		if (!ke)
			return NULL;
		s = ws(ke, end);
		if (s >= end || *s != ':')
			return NULL;
		s = ws(s + 1, end);
		if (ke - 1 - k == klen && memcmp(k, key, (size_t)klen) == 0)
			return s;
		s = json_skip(s, end);
		if (!s)
			return NULL;
		s = ws(s, end);
		if (s < end && *s == ',')
			s++;
	}
}

static const char *locate(const char *js, int len, const char *path)
{
	const char *s = js, *end = js + len;
	while (*path) {
		const char *dot = strchr(path, '.');
		int klen = dot ? (int)(dot - path) : (int)strlen(path);
		s = find_in(s, end, path, klen);
		if (!s)
			return NULL;
		path += klen;
		if (*path == '.')
			path++;
	}
	return ws(s, end);
}

int json_get(const char *js, int len, const char *path, char *out, int outmax)
{
	const char *end = js + len, *s = locate(js, len, path), *e;
	if (outmax > 0)
		out[0] = 0;
	if (!s || s >= end)
		return JT_NONE;
	e = json_skip(s, end);
	if (!e)
		return JT_NONE;
	copy_value(s, e, out, outmax);
	return type_of(s);
}

double json_num(const char *js, int len, const char *path, int *found)
{
	char b[32];
	int t = json_get(js, len, path, b, sizeof(b));
	if (found)
		*found = t == JT_NUMBER;
	return t == JT_NUMBER ? strtod(b, NULL) : 0;
}

int json_members(const char *s, const char *end, json_member_fn fn, void *arg)
{
	char key[24], val[48];
	s = ws(s, end);
	if (s >= end || *s != '{')
		return -1;
	s++;
	for (;;) {
		const char *k, *ke, *v, *ve;
		s = ws(s, end);
		if (s >= end)
			return -1;
		if (*s == '}')
			return 0;
		if (*s != '"')
			return -1;
		k = s;
		ke = skip_string(s, end);
		if (!ke)
			return -1;
		copy_value(k, ke, key, sizeof(key));
		s = ws(ke, end);
		if (s >= end || *s != ':')
			return -1;
		v = ws(s + 1, end);
		ve = json_skip(v, end);
		if (!ve)
			return -1;
		if (*v == '{' || *v == '[')
			val[0] = 0;
		else
			copy_value(v, ve, val, sizeof(val));
		fn(arg, key, type_of(v), val);
		s = ws(ve, end);
		if (s < end && *s == ',')
			s++;
	}
}
