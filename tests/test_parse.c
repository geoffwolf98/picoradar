/* PicoRadar - parser tests (PC): ./test_parse */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "adsb.h"
#include "json.h"
#include "kinds.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static ac_table_t t;
static adsb_parser_t p;
static void feed(const char *s, int step)
{
	adsb_begin(&p, &t);
	for (int i = 0, n = (int)strlen(s); i < n; i += step)
		adsb_feed(&p, s + i, step < n - i ? step : n - i);
	adsb_end(&p, 1);
}
int main(void)
{
	CHECK(adsb_init(&t, 200) == 0 && t.max == 200);
	/* readsb / tar1090 aircraft.json */
	const char *rs = "{ \"now\" : 1765321000.1,\n  \"messages\" : 123,\n  \"aircraft\" : [\n"
		"{\"hex\":\"406a93\",\"flight\":\"EZY12AB \",\"alt_baro\":\"ground\",\"gs\":12.3,\"track\":270.0,\"lat\":51.15,\"lon\":-0.19,\"mlat\":[],\"tisb\":[],\"messages\":5,\"seen\":0.2,\"rssi\":-20.1},\n"
		"{\"hex\":\"~123abc\",\"alt_baro\":3500,\"type\":\"tisb_other\",\"lat\":51.2,\"lon\":-0.2,\"nav_modes\":[\"autopilot\",\"vnav\"],\"squawk\":\"7700\"},\n"
		"{\"hex\":\"4ca123\",\"altitude\":37000,\"vert_rate\":-640}\n  ]\n}";
	feed(rs, 1);
	CHECK(t.n == 3);
	ac_t *a = adsb_find(&t, 0x406a93);
	CHECK(a && !strcmp(a->flight, "EZY12AB") && a->alt == ALT_GROUND && a->track == 270 && a->has_pos);
	a = adsb_find(&t, 0x123abc | (1u << 24));
	CHECK(a && a->alt == 3500 && a->emergency && !strcmp(a->squawk, "7700"));
	a = adsb_find(&t, 0x4ca123);
	CHECK(a && a->alt == 37000 && a->vrate == -640 && !a->has_pos && a->track == -1);
	/* the APIs' "ac", a string holding brackets and braces, and a trail */
	const char *api = "{\"ac\":[{\"hex\":\"406a93\",\"flight\":\"EZY12AB\",\"desc\":\"A [weird] {name}\",\"lat\":51.16,\"lon\":-0.18,\"alt_baro\":1200,\"r\":\"G-EZAB\",\"t\":\"A320\",\"ownOp\":\"easyJet \\\"UK\\\"\"}],\"msg\":\"No error\",\"total\":1}";
	feed(api, 7);
	CHECK(t.n == 1);
	a = adsb_find(&t, 0x406a93);
	CHECK(a && adsb_trail_n(a) == 1 && !strcmp(a->reg, "G-EZAB") && !strcmp(a->type, "A320"));
	/* an object too big for the buffer still gives its first members */
	char *big = malloc(10000);
	strcpy(big, "{\"ac\":[{\"hex\":\"abcdef\",\"flight\":\"BIG1\",\"lat\":50,\"lon\":1,\"junk\":\"");
	for (int i = 0; i < 4000; i++) strcat(big, "x");
	strcat(big, "\",\"alt_baro\":5},{\"hex\":\"000001\",\"lat\":1,\"lon\":2}]}");
	feed(big, 13);
	free(big);
	CHECK(t.n == 2 && adsb_find(&t, 0xabcdef) && adsb_find(&t, 0xabcdef)->has_pos && adsb_find(&t, 1));
	/* a failed update keeps the table */
	adsb_begin(&p, &t);
	adsb_end(&p, 0);
	CHECK(t.n == 2);
	/* json_get */
	const char *r = "{\"response\":{\"flightroute\":{\"origin\":{\"iata_code\":\"LGW\",\"name\":\"M\\u00e1laga\"}},\"list\":[1,{\"x\":\"y\"}]}}";
	char out[32];
	CHECK(json_get(r, (int)strlen(r), "response.flightroute.origin.iata_code", out, sizeof(out)) == JT_STRING && !strcmp(out, "LGW"));
	CHECK(json_get(r, (int)strlen(r), "response.flightroute.origin.name", out, sizeof(out)) == JT_STRING && !strcmp(out, "M\xc3\xa1laga"));
	CHECK(json_get(r, (int)strlen(r), "response.list.1.x", out, sizeof(out)) == JT_STRING && !strcmp(out, "y"));
	CHECK(json_get(r, (int)strlen(r), "response.nope", out, sizeof(out)) == JT_NONE);
	CHECK(json_get("{\"response\":\"unknown callsign\"}", 31, "response.flightroute", NULL, 0) == JT_NONE);
	int f;
	CHECK(json_num("{\"location\":{\"lat\":51.5,\"lng\":-0.1}}", 36, "location.lng", &f) == -0.1 && f);
	/* full table: the nearest are kept, and the rest counted */
	{
		static ac_table_t s2;
		static adsb_parser_t p2;
		const char *three = "{\"ac\":[{\"hex\":\"000001\",\"lat\":52.0,\"lon\":0},"
			"{\"hex\":\"000002\",\"lat\":51.0,\"lon\":0},{\"hex\":\"000003\",\"lat\":51.5,\"lon\":0},"
			"{\"hex\":\"000004\"}]}";
		adsb_init(&s2, 2);
		CHECK(s2.max == 50);	/* 50 at least */
		s2.max = 2;		/* (for the test) */
		s2.home_lat = 51.0;
		s2.home_lon = 0;
		adsb_begin(&p2, &s2);
		adsb_feed(&p2, three, (int)strlen(three));
		adsb_end(&p2, 1);
		CHECK(s2.n == 2 && adsb_find(&s2, 2) && adsb_find(&s2, 3) && !adsb_find(&s2, 1) && s2.dropped == 2);
		free(s2.ac);
	}
	/* kinds of aircraft and airline names */
	{
		ac_t k;
		char code[4];
#define KIND(fl, ty, ca, mil, want) do { memset(&k, 0, sizeof(k)); strcpy(k.flight, fl); strcpy(k.type, ty); \
		strcpy(k.cat, ca); k.military = mil; CHECK(ac_kind(&k) == (want)); } while (0)
		KIND("RYR4TA", "B738", "A3", 0, KIND_AIRLINER);
		KIND("BAW2271", "B77W", "A5", 0, KIND_HEAVY);
		KIND("RRR2232", "A400", "A5", 1, KIND_MILITARY);
		KIND("RRR9", "A332", "", 0, KIND_MILITARY);		/* by callsign, no flag */
		KIND("DHK8", "B752", "A4", 0, KIND_CARGO);
		KIND("GBHHG", "C172", "A3", 0, KIND_PRIVATE);		/* light type wins over a wrong category */
		KIND("GOCCK", "R44", "", 0, KIND_HELI);
		KIND("HELI1", "EC35", "A7", 0, KIND_HELI);
		KIND("", "", "B1", 0, KIND_GLIDER);
		KIND("NJE7KR", "E55P", "A2", 0, KIND_PRIVATE);		/* NetJets */
		KIND("", "", "", 0, KIND_OTHER);
		strcpy(k.flight, "EZY82KL");
		CHECK(!strcmp(airline_code(&k, code), "EZY") && !strcmp(airline_name(code), "easyJet"));
		strcpy(k.flight, "GBHHG");
		CHECK(airline_code(&k, code)[0] == 0 && airline_name(code) == NULL);
	}
	printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
	return fails != 0;
}
