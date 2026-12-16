/*
 * PicoRadar - Wi-Fi (CYW43) and a small HTTP / HTTPS client on lwIP's
 * altcp layer (plain TCP, or TLS through mbedTLS).  Polled from the main
 * loop (pico_cyw43_arch_lwip_poll): no threads.
 *
 * TLS: the connection is encrypted, but the server's certificate is not
 * checked against a list of trusted roots (lwIP's default, VERIFY_OPTIONAL
 * with no CA).  Fine for public flight data; see README.
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/cyw43_driver.h"
#include "hardware/clocks.h"
#include "lwip/dns.h"
#include "lwip/altcp.h"
#include "lwip/altcp_tcp.h"
#include "lwip/altcp_tls.h"
#include "mbedtls/ssl.h"
#include "plat.h"

#define HTTP_TIMEOUT_MS 25000
#include "../src/app.h"
#define UA "PicoRadar/" PF_VERSION " (+https://github.com/geoffwolf98/picoradar)"

/* ------------------------------------------------------------------ */
/* Wi-Fi */

static int wstate = NET_OFF, wifi_on;
static char w_ssid[64], w_pass[64];
static char ipstr[16];
static uint32_t last_check, retry_at;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static uint32_t country_code(const char *c)
{
	if (!c || strlen(c) != 2)
		return CYW43_COUNTRY_WORLDWIDE;	/* the most restrictive channel set */
	return CYW43_COUNTRY(toupper((unsigned char)c[0]), toupper((unsigned char)c[1]), 0);
}

static void join(void)
{
	cyw43_arch_wifi_connect_async(w_ssid, w_pass, w_pass[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN);
	wstate = NET_JOINING;
	last_check = now_ms();
}

int net_start(const char *ssid, const char *pass, const char *country)
{
	if (!ssid || !ssid[0]) {
		wstate = NET_NOCONF;
		return -1;
	}
	snprintf(w_ssid, sizeof(w_ssid), "%s", ssid);
	snprintf(w_pass, sizeof(w_pass), "%s", pass ? pass : "");
	/* the Wi-Fi chip's SPI runs at sys / (2 x divider): keep it near the
	 * stock speed when overclocked */
	if (clock_get_hz(clk_sys) > 160000000)
		cyw43_set_pio_clkdiv_int_frac8(3, 0);
	if (cyw43_arch_init_with_country(country_code(country))) {
		wstate = NET_FAIL;
		return -1;
	}
	wifi_on = 1;
	cyw43_arch_enable_sta_mode();
	join();
	return 0;
}

int net_state(void) { return wstate; }
const char *net_ip(void) { return wstate == NET_UP ? ipstr : ""; }

void net_poll(void)
{
	uint32_t t;
	if (!wifi_on)
		return;
	cyw43_arch_poll();
	t = now_ms();
	if (t - last_check < 250)
		return;
	last_check = t;
	int ls = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
	switch (wstate) {
	case NET_JOINING:
		if (ls == CYW43_LINK_UP) {
			const ip4_addr_t *a = netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]);
			snprintf(ipstr, sizeof(ipstr), "%s", ip4addr_ntoa(a));
			wstate = NET_UP;
		} else if (ls == CYW43_LINK_BADAUTH) {
			wstate = NET_BADAUTH;
		} else if (ls == CYW43_LINK_NONET) {
			wstate = NET_NONET;
			retry_at = t + 10000;
		} else if (ls == CYW43_LINK_FAIL) {
			wstate = NET_FAIL;
			retry_at = t + 10000;
		}
		break;
	case NET_UP:
		if (ls != CYW43_LINK_UP) {	/* dropped: join again in a moment */
			wstate = NET_FAIL;
			retry_at = t + 3000;
		}
		break;
	case NET_NONET:
	case NET_FAIL:
		if ((int32_t)(t - retry_at) >= 0)
			join();
		break;
	}
}

/* ---- scanning for access points (Wi-Fi positioning) ---- */

static wifi_ap_t scan_res[24];
static int scan_n, scanning;

static int scan_cb(void *env, const cyw43_ev_scan_result_t *r)
{
	(void)env;
	if (!r)
		return 0;
	for (int i = 0; i < scan_n; i++)
		if (!memcmp(scan_res[i].bssid, r->bssid, 6)) {
			if (r->rssi > scan_res[i].rssi)
				scan_res[i].rssi = (int8_t)r->rssi;
			return 0;
		}
	if (scan_n < (int)(sizeof(scan_res) / sizeof(scan_res[0]))) {
		memcpy(scan_res[scan_n].bssid, r->bssid, 6);
		scan_res[scan_n].rssi = (int8_t)(r->rssi < -127 ? -127 : r->rssi);
		scan_res[scan_n].channel = (uint8_t)r->channel;
		scan_n++;
	}
	return 0;
}

int wifi_scan_begin(void)
{
	cyw43_wifi_scan_options_t opts;
	if (!wifi_on)
		return -1;
	memset(&opts, 0, sizeof(opts));
	scan_n = 0;
	if (cyw43_wifi_scan(&cyw43_state, &opts, NULL, scan_cb))
		return -1;
	scanning = 1;
	return 0;
}

int wifi_scan_poll(wifi_ap_t *out, int max, int *n)
{
	if (!scanning)
		return 1;
	if (cyw43_wifi_scan_active(&cyw43_state))
		return 0;
	scanning = 0;
	*n = scan_n < max ? scan_n : max;
	memcpy(out, scan_res, sizeof(wifi_ap_t) * (size_t)*n);
	return 1;
}

/* ------------------------------------------------------------------ */
/* HTTP */

enum { P_IDLE, P_DNS, P_CONNECT, P_HEAD, P_BODY, P_DONE, P_FAIL };
enum { B_CLOSE, B_LENGTH, B_CHUNKED };
enum { C_SIZE, C_EXT, C_DATA, C_CRLF, C_END };

static struct {
	int phase;
	int tls;
	char host[64];
	uint16_t port;
	char req[3072];
	int req_len, req_sent;
	struct altcp_pcb *pcb;
	ip_addr_t addr;
	uint32_t started, last_rx;
	http_sink_fn sink;
	void *arg;
	char head[1024];
	int head_n;
	int status;
	int body_mode;
	long remain;		/* B_LENGTH: bytes to go; chunked: of this chunk */
	int cstate;
	char err[48];
	int keep;		/* keep the connection for the next request */
	int reused;		/* sent on a kept connection */
	int retried;
	int server_close;	/* "Connection: close" in the reply */
} h;

/* the connection, which can outlive a request (keep-alive) */
static struct {
	struct altcp_pcb *pcb;
	char host[64];
	uint16_t port;
	int tls;
	int dead;		/* the server closed it while idle */
} c;
static int keep_next;
static char extra_hdr[96];	/* one more header for the next request */

void http_header(const char *line)
{
	snprintf(extra_hdr, sizeof(extra_hdr), "%s", line ? line : "");
}

void http_keepalive(int on)
{
	keep_next = on;
}

static struct altcp_tls_config *tls_cfg;
static int start_lookup(void);

static void fail(const char *why)
{
	if (h.phase != P_DONE && h.phase != P_FAIL) {
		snprintf(h.err, sizeof(h.err), "%s", why);
		h.phase = P_FAIL;
	}
}

static void finish(void)
{
	if (h.phase != P_FAIL)
		h.phase = P_DONE;
}

static void drop_pcb(void)
{
	c.dead = 0;
	if (!c.pcb)
		return;
	altcp_arg(c.pcb, NULL);
	altcp_recv(c.pcb, NULL);
	altcp_err(c.pcb, NULL);
	altcp_sent(c.pcb, NULL);
	if (altcp_close(c.pcb) != ERR_OK)
		altcp_abort(c.pcb);
	c.pcb = NULL;
}

/* body bytes, after the headers */
static void body(const char *d, int n)
{
	if (h.phase != P_BODY)
		return;
	if (h.body_mode == B_CLOSE) {
		h.sink(h.arg, d, n);
		return;
	}
	if (h.body_mode == B_LENGTH) {
		if (n > h.remain)
			n = (int)h.remain;
		h.sink(h.arg, d, n);
		h.remain -= n;
		if (h.remain <= 0)
			finish();
		return;
	}
	/* chunked */
	while (n > 0 && h.phase == P_BODY) {
		char c;
		switch (h.cstate) {
		case C_SIZE:
			c = *d++;
			n--;
			if (isxdigit((unsigned char)c))
				h.remain = h.remain * 16 + (isdigit((unsigned char)c) ? c - '0' : (tolower((unsigned char)c) - 'a' + 10));
			else if (c == ';')
				h.cstate = C_EXT;
			else if (c == '\n')
				h.cstate = h.remain ? C_DATA : C_END;
			break;
		case C_EXT:
			c = *d++;
			n--;
			if (c == '\n')
				h.cstate = h.remain ? C_DATA : C_END;
			break;
		case C_DATA: {
			int k = n < h.remain ? n : (int)h.remain;
			h.sink(h.arg, d, k);
			d += k;
			n -= k;
			h.remain -= k;
			if (!h.remain)
				h.cstate = C_CRLF;
			break;
		}
		case C_CRLF:
			c = *d++;
			n--;
			if (c == '\n') {
				h.cstate = C_SIZE;
				h.remain = 0;
			}
			break;
		case C_END:
			finish();
			n = 0;
			break;
		}
		if (h.cstate == C_END)
			finish();
	}
}

static int hdr_has(const char *name, const char *value)
{
	/* case-insensitive "name: ...value..." in the headers */
	size_t nl = strlen(name);
	for (char *s = h.head; *s; ) {
		char *e = strchr(s, '\n');
		if (!strncasecmp(s, name, nl) && s[nl] == ':') {
			if (!value)
				return (int)(s - h.head) + (int)nl + 1;
			for (char *v = s + nl + 1; v < (e ? e : s + strlen(s)); v++)
				if (!strncasecmp(v, value, strlen(value)))
					return 1;
		}
		if (!e)
			break;
		s = e + 1;
	}
	return 0;
}

static void data_in(const char *d, int n)
{
	while (n > 0 && h.phase == P_HEAD) {
		char c = *d++;
		n--;
		if (h.head_n < (int)sizeof(h.head) - 1)
			h.head[h.head_n++] = c;
		h.head[h.head_n] = 0;
		if (h.head_n >= 4 && !memcmp(h.head + h.head_n - 4, "\r\n\r\n", 4)) {
			int at;
			h.status = 0;
			sscanf(h.head, "HTTP/%*s %d", &h.status);
			if (h.status == 100) {	/* "continue": the real headers follow */
				h.head_n = 0;
				continue;
			}
			h.phase = P_BODY;
			h.server_close = hdr_has("Connection", "close");
			if (hdr_has("Transfer-Encoding", "chunked")) {
				h.body_mode = B_CHUNKED;
				h.cstate = C_SIZE;
				h.remain = 0;
			} else if ((at = hdr_has("Content-Length", NULL)) > 0) {
				h.body_mode = B_LENGTH;
				h.remain = atol(h.head + at);
				if (h.remain <= 0)
					finish();
			} else {
				h.body_mode = B_CLOSE;
			}
		}
	}
	if (n > 0)
		body(d, n);
}

static err_t on_recv(void *arg, struct altcp_pcb *pcb, struct pbuf *p, err_t err)
{
	(void)arg;
	if (!p)
		c.dead = 1;	/* no more requests on this one */
	if (!p && h.phase == P_IDLE)
		return ERR_OK;
	if (!p) {	/* the server closed */
		if (h.phase == P_BODY && h.body_mode == B_CLOSE)
			finish();
		else
			fail(h.phase == P_HEAD ? "closed with no reply" : "reply cut short");
		return ERR_OK;
	}
	h.last_rx = now_ms();	/* data still coming: not timed out */
	if (err != ERR_OK) {
		pbuf_free(p);
		return err;
	}
	for (struct pbuf *q = p; q; q = q->next)
		data_in(q->payload, q->len);
	altcp_recved(pcb, p->tot_len);
	pbuf_free(p);
	return ERR_OK;
}

static void send_more(void)
{
	while (c.pcb && h.req_sent < h.req_len) {
		int n = h.req_len - h.req_sent;
		u16_t room = altcp_sndbuf(c.pcb);
		if (n > 1024)
			n = 1024;
		if (n > room)
			n = room;
		if (n <= 0)
			break;
		if (altcp_write(c.pcb, h.req + h.req_sent, (u16_t)n, TCP_WRITE_FLAG_COPY) != ERR_OK)
			break;
		h.req_sent += n;
	}
	if (c.pcb)
		altcp_output(c.pcb);
}

static err_t on_sent(void *arg, struct altcp_pcb *pcb, u16_t len)
{
	(void)arg; (void)pcb; (void)len;
	send_more();
	return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
	char b[32];
	(void)arg;
	c.pcb = NULL;	/* already freed by lwIP */
	if (h.phase == P_IDLE)
		return;
	if (h.phase == P_BODY && h.body_mode == B_CLOSE && err == ERR_CLSD) {
		finish();
		return;
	}
	snprintf(b, sizeof(b), "connection error %d", err);
	fail(h.phase == P_CONNECT ? (h.tls ? "TLS / connect failed" : "connect failed") : b);
}

static err_t on_connected(void *arg, struct altcp_pcb *pcb, err_t err)
{
	(void)arg; (void)pcb;
	if (err != ERR_OK) {
		fail("connect failed");
		return ERR_OK;
	}
	h.phase = P_HEAD;
	send_more();
	return ERR_OK;
}

static void connect_now(void)
{
	if (h.tls) {
		if (!tls_cfg)
			tls_cfg = altcp_tls_create_config_client(NULL, 0);
		if (!tls_cfg) {
			fail("TLS setup failed");
			return;
		}
		c.pcb = altcp_tls_new(tls_cfg, IPADDR_TYPE_V4);
		if (c.pcb)	/* SNI: needed by most hosts */
			mbedtls_ssl_set_hostname(altcp_tls_context(c.pcb), h.host);
	} else {
		c.pcb = altcp_tcp_new_ip_type(IPADDR_TYPE_V4);
	}
	if (!c.pcb) {
		fail("out of memory");
		return;
	}
	snprintf(c.host, sizeof(c.host), "%s", h.host);
	c.port = h.port;
	c.tls = h.tls;
	altcp_arg(c.pcb, NULL);
	altcp_recv(c.pcb, on_recv);
	altcp_sent(c.pcb, on_sent);
	altcp_err(c.pcb, on_err);
	h.phase = P_CONNECT;
	if (altcp_connect(c.pcb, &h.addr, h.port, on_connected) != ERR_OK) {
		drop_pcb();
		fail("connect failed");
	}
}

static void on_dns(const char *name, const ip_addr_t *addr, void *arg)
{
	(void)name; (void)arg;
	if (h.phase != P_DNS)
		return;
	if (!addr) {
		fail("name lookup failed");
		return;
	}
	h.addr = *addr;
	connect_now();
}

int http_begin(const char *url, const char *post, http_sink_fn sink, void *arg)
{
	const char *p, *path;
	int n;
	if (h.phase != P_IDLE)
		http_abort();
	memset(&h, 0, sizeof(h));
	h.keep = keep_next;
	keep_next = 0;
	h.sink = sink;
	h.arg = arg;
	if (wstate != NET_UP) {
		snprintf(h.err, sizeof(h.err), "no Wi-Fi");
		return -1;
	}
	if (!strncmp(url, "https://", 8)) {
		h.tls = 1;
		h.port = 443;
		p = url + 8;
	} else if (!strncmp(url, "http://", 7)) {
		h.port = 80;
		p = url + 7;
	} else {
		snprintf(h.err, sizeof(h.err), "bad URL");
		return -1;
	}
	path = strchr(p, '/');
	n = path ? (int)(path - p) : (int)strlen(p);
	if (!path)
		path = "/";
	if (n >= (int)sizeof(h.host))
		n = sizeof(h.host) - 1;
	memcpy(h.host, p, (size_t)n);
	h.host[n] = 0;
	{
		char *colon = strchr(h.host, ':');
		if (colon) {
			h.port = (uint16_t)atoi(colon + 1);
			*colon = 0;
		}
	}
	h.req_len = snprintf(h.req, sizeof(h.req),
			     "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " UA "\r\n"
			     "Accept: */*\r\nAccept-Encoding: identity\r\nConnection: %s\r\n",
			     post ? "POST" : "GET", path, h.host, h.keep ? "keep-alive" : "close");
	if (extra_hdr[0]) {
		h.req_len += snprintf(h.req + h.req_len, sizeof(h.req) - (size_t)h.req_len, "%s\r\n", extra_hdr);
		extra_hdr[0] = 0;
	}
	if (post)
		h.req_len += snprintf(h.req + h.req_len, sizeof(h.req) - (size_t)h.req_len,
				      "Content-Type: application/json\r\nContent-Length: %d\r\n\r\n%s",
				      (int)strlen(post), post);
	else
		h.req_len += snprintf(h.req + h.req_len, sizeof(h.req) - (size_t)h.req_len, "\r\n");
	if (h.req_len >= (int)sizeof(h.req)) {
		snprintf(h.err, sizeof(h.err), "request too long");
		return -1;
	}
	h.started = now_ms();
	/* a kept connection to the same server: send on it */
	if (c.pcb && !c.dead && c.port == h.port && c.tls == h.tls && !strcmp(c.host, h.host)) {
		h.reused = 1;
		h.phase = P_HEAD;
		send_more();
		return 0;
	}
	drop_pcb();
	return start_lookup();
}

static int start_lookup(void)
{
	h.phase = P_DNS;
	err_t e = dns_gethostbyname(h.host, &h.addr, on_dns, NULL);
	if (e == ERR_OK)
		connect_now();
	else if (e != ERR_INPROGRESS)
		fail("name lookup failed");
	return 0;
}

int http_poll(void)
{
	if (h.phase == P_IDLE) {
		if (c.dead)
			drop_pcb();
		return HTTP_IDLE;
	}
	/* a kept connection the server had quietly dropped: once more on a new one */
	if (h.phase == P_FAIL && h.reused && !h.retried && h.head_n == 0) {
		drop_pcb();
		h.retried = 1;
		h.reused = 0;
		h.req_sent = 0;
		h.err[0] = 0;
		h.started = now_ms();
		start_lookup();
		return HTTP_BUSY;
	}
	/* until the reply starts: 25 s in all; then as long as data keeps
	 * coming (a big reply on a slow link), up to 2 minutes */
	if ((h.phase == P_DNS || h.phase == P_CONNECT || h.phase == P_HEAD) &&
	    now_ms() - h.started > HTTP_TIMEOUT_MS)
		fail(h.phase == P_CONNECT ? "connect timed out" : "timed out");
	if (h.phase == P_BODY && (now_ms() - h.last_rx > HTTP_TIMEOUT_MS || now_ms() - h.started > 120000))
		fail("timed out");
	if (h.phase == P_DONE || h.phase == P_FAIL) {
		int r = h.phase == P_DONE ? HTTP_DONE : HTTP_FAIL;
		if (r != HTTP_DONE || !h.keep || h.server_close || h.body_mode == B_CLOSE || c.dead)
			drop_pcb();
		h.phase = P_IDLE;
		return r;
	}
	return HTTP_BUSY;
}

int http_status(void) { return h.status; }

int http_reply_header(const char *name, char *out, int max)
{
	int at = hdr_has(name, NULL), n = 0;
	out[0] = 0;
	if (at <= 0)
		return -1;
	while (h.head[at] == ' ')
		at++;
	while (h.head[at] && h.head[at] != '\r' && h.head[at] != '\n' && n < max - 1)
		out[n++] = h.head[at++];
	out[n] = 0;
	return n;
}
const char *http_error(void) { return h.err; }

void http_abort(void)
{
	drop_pcb();
	h.phase = P_IDLE;
}

/* mbedTLS's clock (MBEDTLS_PLATFORM_MS_TIME_ALT): milliseconds since start */
#include "mbedtls/platform_time.h"
mbedtls_ms_time_t mbedtls_ms_time(void)
{
	return (mbedtls_ms_time_t)now_ms();
}
