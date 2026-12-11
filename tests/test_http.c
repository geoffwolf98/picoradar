/* PicoRadar - HTTP reply parsing in pico/net.c, on a PC */
#include "../pico/net.c"
#include <stdio.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static char got[8192]; static int gotn;
static void sink(void *a, const char *d, int n) { memcpy(got + gotn, d, (size_t)n); gotn += n; got[gotn] = 0; }
static int run(const char *reply, int step, int close_at_end)
{
	gotn = 0; got[0] = 0;
	wstate = NET_UP;
	CHECK(http_begin("https://api.example.com/v2/point/1/2/3", NULL, sink, NULL) == 0);
	on_connected(NULL, &mock_pcb, ERR_OK);
	int n = (int)strlen(reply);
	for (int i = 0; i < n; i += step) {
		struct pbuf p = { NULL, (void *)(reply + i), 0, 0 };
		p.len = p.tot_len = (u16_t)(step < n - i ? step : n - i);
		on_recv(NULL, &mock_pcb, &p, ERR_OK);
	}
	if (close_at_end)
		on_recv(NULL, &mock_pcb, NULL, ERR_OK);
	return http_poll();
}
int main(void)
{
	const char *chunked = "HTTP/1.1 200 OK\r\nDate: x\r\ntransfer-encoding: chunked\r\nContent-Type: application/json\r\n\r\n"
		"7\r\n{\"ac\":[\r\n18;ext=1\r\n{\"hex\":\"abc\",\"lat\":1.5}]\r\n1\r\n}\r\n0\r\n\r\n";
	for (int step = 1; step < 40; step += 3) {
		CHECK(run(chunked, step, 0) == HTTP_DONE);
		CHECK(!strcmp(got, "{\"ac\":[{\"hex\":\"abc\",\"lat\":1.5}]}"));
		CHECK(http_status() == 200);
	}
	const char *len = "HTTP/1.1 404 Not Found\r\nContent-Length: 13\r\n\r\n{\"error\":\"x\"}trailing junk";
	CHECK(run(len, 5, 0) == HTTP_DONE && http_status() == 404 && !strcmp(got, "{\"error\":\"x\"}"));
	const char *cl = "HTTP/1.0 200 OK\r\nServer: lighttpd\r\n\r\n{\"aircraft\":[]}";
	CHECK(run(cl, 4, 1) == HTTP_DONE && !strcmp(got, "{\"aircraft\":[]}"));
	CHECK(run("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort", 3, 1) == HTTP_FAIL);
	CHECK(run("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}", 2, 0) == HTTP_DONE && !strcmp(got, "{}"));
	/* the request line and Host header */
	wstate = NET_UP;
	http_begin("http://192.168.1.50:8080/tar1090/data/aircraft.json", NULL, sink, NULL);
	CHECK(!strcmp(h.host, "192.168.1.50") && h.port == 8080 && !h.tls);
	CHECK(!strncmp(h.req, "GET /tar1090/data/aircraft.json HTTP/1.1\r\nHost: 192.168.1.50\r\n", 62));
	http_begin("https://api.adsbdb.com", "{\"a\":1}", sink, NULL);
	CHECK(!strcmp(h.host, "api.adsbdb.com") && h.port == 443 && h.tls && strstr(h.req, "POST / HTTP/1.1") && strstr(h.req, "Content-Length: 7\r\n\r\n{\"a\":1}"));
	/* keep-alive: the second request goes out on the same connection */
	const char *ok2 = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
	http_keepalive(1);
	CHECK(run(ok2, 9, 0) == HTTP_DONE && c.pcb != NULL);
	http_keepalive(1);
	CHECK(http_begin("https://api.example.com/tile/1", NULL, sink, NULL) == 0 && h.reused && h.phase == P_HEAD);
	CHECK(strstr(h.req, "Connection: keep-alive") != NULL);
	/* ...but the server had dropped it: one retry on a new connection */
	on_recv(NULL, &mock_pcb, NULL, ERR_OK);
	CHECK(http_poll() == HTTP_BUSY && h.retried && !h.reused && h.phase == P_CONNECT);
	on_connected(NULL, &mock_pcb, ERR_OK);
	{
		struct pbuf p = { NULL, (void *)ok2, 0, 0 };
		p.len = p.tot_len = (u16_t)strlen(ok2);
		gotn = 0;
		on_recv(NULL, &mock_pcb, &p, ERR_OK);
	}
	CHECK(http_poll() == HTTP_DONE && !strcmp(got, "{}"));
	/* a different server: a new connection */
	http_keepalive(1);
	CHECK(http_begin("https://other.example.com/x", NULL, sink, NULL) == 0 && !h.reused);
	http_abort();
	/* the server says close: not kept */
	http_keepalive(1);
	CHECK(run("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\n{}", 6, 0) == HTTP_DONE && c.pcb == NULL);
	/* no keep-alive asked: not kept */
	CHECK(run(ok2, 6, 0) == HTTP_DONE && c.pcb == NULL);
	/* an extra header goes on the next request only */
	wstate = NET_UP;
	http_header("x-api-key: abc");
	http_begin("https://api.adsb.lol/v2/point/1/2/3", NULL, sink, NULL);
	CHECK(strstr(h.req, "x-api-key: abc\r\n") != NULL);
	http_abort();
	http_begin("https://api.adsb.lol/v2/point/1/2/3", NULL, sink, NULL);
	CHECK(strstr(h.req, "x-api-key") == NULL);
	http_abort();
	{
		char v[16];
		CHECK(run("HTTP/1.1 429 Too Many Requests\r\nretry-after: 3600\r\nContent-Length: 2\r\n\r\nno", 7, 0) == HTTP_DONE);
		CHECK(http_status() == 429 && http_reply_header("Retry-After", v, sizeof(v)) == 4 && !strcmp(v, "3600"));
	}
	printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
	return fails != 0;
}
