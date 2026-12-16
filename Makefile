# PicoRadar - PC side: the test harness and tests (the firmware: see pico/CMakeLists.txt)
CFLAGS = -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-misleading-indentation
SRC = src/app.c src/cache.c src/ships.c src/kinds.c src/adsb.c src/json.c src/geo.c src/fb.c src/tiles.c src/tiledec.c src/font.c src/inflate.c src/gfx.c fonts/fonts.c \
      third_party/pngle/pngle.c third_party/pngle/miniz.c third_party/tjpgd/tjpgd.c

all: pf_host test_parse test_http

pf_host: host/plat_host.c $(SRC)
	$(CC) $(CFLAGS) -DPNGLE_NO_GAMMA_CORRECTION -I src -I fonts -I third_party/pngle -I third_party/tjpgd $^ -lm -o $@

test_parse: tests/test_parse.c src/adsb.c src/json.c src/geo.c src/kinds.c src/ships.c
	$(CC) $(CFLAGS) -I src $^ -lm -o $@

test_http: tests/test_http.c pico/net.c
	$(CC) -g -w -I tests/mock -I src tests/test_http.c -o $@

test: test_parse test_http
	./test_parse && ./test_http

clean:
	rm -f pf_host test_parse test_http
