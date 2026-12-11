/* stand-ins for the Pico SDK, lwIP and mbedTLS, enough to test net.c's HTTP parsing on a PC */
#ifndef MOCK_H
#define MOCK_H
#include <stdint.h>
#include <stddef.h>
#include <strings.h>
typedef int8_t err_t; typedef uint16_t u16_t; typedef uint8_t u8_t;
enum { ERR_OK = 0, ERR_MEM = -1, ERR_INPROGRESS = -5, ERR_CLSD = -15 };
struct altcp_pcb { int x; };
struct pbuf { struct pbuf *next; void *payload; u16_t len, tot_len; };
typedef struct { uint32_t addr; } ip_addr_t, ip4_addr_t;
struct altcp_tls_config { int x; };
typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return 0; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)t; }
#define TCP_WRITE_FLAG_COPY 1
#define IPADDR_TYPE_V4 0
static inline void altcp_arg(struct altcp_pcb *p, void *a) {}
static inline void altcp_recv(struct altcp_pcb *p, void *f) {}
static inline void altcp_err(struct altcp_pcb *p, void *f) {}
static inline void altcp_sent(struct altcp_pcb *p, void *f) {}
static inline err_t altcp_close(struct altcp_pcb *p) { return 0; }
static inline void altcp_abort(struct altcp_pcb *p) {}
static inline void altcp_recved(struct altcp_pcb *p, u16_t n) {}
static inline u16_t altcp_sndbuf(struct altcp_pcb *p) { return 5000; }
static inline err_t altcp_write(struct altcp_pcb *p, const void *d, u16_t n, int f) { return 0; }
static inline err_t altcp_output(struct altcp_pcb *p) { return 0; }
static inline err_t altcp_connect(struct altcp_pcb *p, ip_addr_t *a, u16_t port, void *f) { return 0; }
static struct altcp_pcb mock_pcb;
static inline struct altcp_pcb *altcp_tcp_new_ip_type(int t) { return &mock_pcb; }
static inline struct altcp_pcb *altcp_tls_new(struct altcp_tls_config *c, int t) { return &mock_pcb; }
static struct altcp_tls_config mock_cfg;
static inline struct altcp_tls_config *altcp_tls_create_config_client(const u8_t *c, size_t n) { return &mock_cfg; }
static inline void *altcp_tls_context(struct altcp_pcb *p) { return 0; }
static inline int mbedtls_ssl_set_hostname(void *s, const char *h) { return 0; }
static inline err_t dns_gethostbyname(const char *h, ip_addr_t *a, void *cb, void *arg) { return ERR_OK; }
static inline int pbuf_free(struct pbuf *p) { return 0; }
typedef int64_t mbedtls_ms_time_t;
/* cyw43 */
typedef struct { uint8_t bssid[6]; int16_t rssi; uint16_t channel; } cyw43_ev_scan_result_t;
typedef struct { int x; } cyw43_wifi_scan_options_t;
struct netif { int x; };
typedef struct { struct netif netif[1]; } cyw43_t;
static cyw43_t cyw43_state;
#define CYW43_ITF_STA 0
#define CYW43_COUNTRY(a, b, r) ((a) | ((b) << 8) | ((r) << 16))
#define CYW43_COUNTRY_WORLDWIDE CYW43_COUNTRY('X', 'X', 0)
#define CYW43_AUTH_WPA2_MIXED_PSK 1
#define CYW43_AUTH_OPEN 0
enum { CYW43_LINK_DOWN, CYW43_LINK_JOIN, CYW43_LINK_NOIP, CYW43_LINK_UP, CYW43_LINK_FAIL = -1, CYW43_LINK_NONET = -2, CYW43_LINK_BADAUTH = -3 };
static inline int cyw43_arch_init_with_country(uint32_t c) { return 0; }
static inline void cyw43_arch_enable_sta_mode(void) {}
static inline int cyw43_arch_wifi_connect_async(const char *s, const char *p, int a) { return 0; }
static inline void cyw43_arch_poll(void) {}
static inline int cyw43_tcpip_link_status(cyw43_t *s, int i) { return CYW43_LINK_UP; }
static inline const ip4_addr_t *netif_ip4_addr(struct netif *n) { static ip4_addr_t a; return &a; }
static inline const char *ip4addr_ntoa(const ip4_addr_t *a) { return "1.2.3.4"; }
static inline int cyw43_wifi_scan(cyw43_t *s, cyw43_wifi_scan_options_t *o, void *e, void *cb) { return 0; }
static inline int cyw43_wifi_scan_active(cyw43_t *s) { return 0; }
enum { clk_sys };
static inline uint32_t clock_get_hz(int c) { return 150000000; }
static inline void cyw43_set_pio_clkdiv_int_frac8(uint32_t i, uint8_t f) {}
#endif
