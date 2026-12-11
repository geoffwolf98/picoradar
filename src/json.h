/*
 * PicoRadar - small JSON helpers: a value by dotted path in a buffer,
 * and a cursor for walking one object's members.
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_JSON_H
#define PF_JSON_H

enum { JT_NONE, JT_STRING, JT_NUMBER, JT_TRUE, JT_FALSE, JT_NULL, JT_OBJECT, JT_ARRAY };

/* skip whitespace and one value from s; returns the end, NULL on error */
const char *json_skip(const char *s, const char *end);
/* the value at path ("response.flightroute.origin.name"; array
 * elements as "0", "1", ...).  Strings are unescaped into out; other
 * values are copied raw.  Returns JT_* (JT_NONE: missing). */
int json_get(const char *js, int len, const char *path, char *out, int outmax);
/* the same, as a number (0 if missing or not a number) */
double json_num(const char *js, int len, const char *path, int *found);

/* walk the members of the object at s: call for each with the key, the
 * value's type and its text (strings unescaped, others raw, both cut
 * to fit vmax) */
typedef void (*json_member_fn)(void *arg, const char *key, int type, const char *val);
int json_members(const char *s, const char *end, json_member_fn fn, void *arg);

#endif
