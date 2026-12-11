# PicoRadar

(Called PicoFlight up to 0.5.2. On first start PicoRadar renames an old
`/PICOFLT` folder on the card to `/PICORADAR`, and `PFLIGHT.CFG` to
`PICORADAR.CFG`, so settings, map packs and the tile cache carry over.)

A live flight tracker for the ClockworkPi **PicoCalc** with a **Raspberry Pi Pico 2 W**.
Aircraft are drawn over a live map (satellite, topographic, street or dark),
or on a green CRT radar screen with a sweeping beam. There's a list view and a
detail page showing each flight's route.

## New in 0.6.1

* **Map cache limit** (Settings): none, 250 MB, 500 MB, 1 GB (default),
  2 GB or 4 GB, with how much is in use. Every tile is 128 KB, so it is
  counted once at start-up and kept up to date as tiles arrive. Over the
  limit, the tiles farthest from home go first (measured to the nearest
  edge of each tile, so a low-zoom tile covering home stays) until the
  cache is at 80% of the limit. Lowering the limit trims straight away.
* **Clear map cache** (Settings): Enter, then Enter again to confirm.
* The Settings page scrolls (it has 18 rows now). Messages on the Settings,
  list and detail pages show over the bottom hint line, so they never cover
  the row being changed; settings that need a restart say so in their row.

## New in 0.6.0

* Renamed **PicoRadar** (from PicoFlight, which clashed with another
  project's name). Card folder `/PICORADAR`, settings `PICORADAR.CFG`; an old
  `/PICOFLT` folder is taken over on first start.
* First release on GitHub.

## New in 0.5.2

* **Radar ping** (Settings): off, classic, deep sonar, submarine, short blip.
  Each aircraft pings as the beam passes it, in radar view only (the map
  stays quiet), and only aircraft shown (the Show filter) and on the scope.
  While a ping is still sounding, further hits are skipped, so it never
  piles up: the longer sounds ping less often. Changing the setting plays
  the sound once so you can hear it.
* The sound is made on the fly in a 16 kHz timer interrupt and played on
  the PicoCalc's speakers by PWM (GP26 / GP27, as simimod does); an echo is
  the same ping again, later and quieter, so there is no sample buffer.

## New in 0.5.1

* **One scale for map and radar**: + and - (the zoom level) set both, so V
  switches view without a jump. The top bar shows the scale in both views
  as the distance from the centre to the edge (14 nm at zoom 9 here). Range
  rings are a round distance apart (0.5, 1, 2, 5, 10, 20, 25, 50 nm...) by the
  same rule in both views. (The separate radar range setting is gone.)
* **Shift+H: home here for now.** Home moves to the centre of the screen:
  aircraft are fetched around it straight away and distances and bearings
  are measured from it. It isn't saved; "TEMP" shows in the top bar and home
  is drawn orange. H goes back to your real home (and fetches there).

## New in 0.5.0

* **More aircraft**: Settings, "Max aircraft": 100 to 800 (default 400, was a
  fixed 200). Each aircraft takes 108 bytes; the paths flown come from a
  shared pool of 160, kept for the nearest aircraft (far-off dots don't need
  one). When the table is full, the nearest aircraft are kept (a farther one
  makes room for a nearer one) and the top bar shows "400+". The size is set
  at start-up: Shift+R after changing it. If RAM runs short it takes fewer.
* **CPU clock**: Settings, "CPU clock": 150 MHz (stock) or 200 MHz (at
  1.15 V), from the next start (Shift+R). At 200 MHz the LCD runs at 50 MHz
  instead of 37.5, TLS and tile decoding are about a third quicker; the SD
  card is set back to 25 MHz, the Wi-Fi chip's SPI divider goes from 2 to 3,
  and the PSRAM re-tunes itself (Settings shows its speed).
* The long type name and owner no longer come from the aircraft feed (the
  detail page gets them from adsbdb), to make room for more aircraft.

## New in 0.4.1

* Radar arrows now move the scope like the map's arrows move the map
  (a quarter of the range each press), so you can look off to one side as on
  a real off-centre display. Home shows as a ring wherever it is on the
  scope; H brings the centre back home, F follows the selected aircraft.
  + and - set the range; Shift+Left / Shift+Right step round the scope.
* TODO.md: the to-do list (clock speed setting, more than 200 aircraft).

## New in 0.4.0: kinds of aircraft

* **Colour by kind** (C, or Settings "Colour by"): military red, airliners
  white, heavies (A5: 777, A350, A380) light blue, cargo orange, private and
  light aircraft green, helicopters cyan, gliders lime, drones and unknown
  violet. Emergencies flash red and yellow. "Colour by altitude" is as before.
* **Icon shapes**: airliner, a bigger one for heavies, a straight-wing light
  aircraft, a delta for military, a rotor for helicopters, long wings for
  gliders, a diamond when there's no heading.
* **Show** (K cycles, or Settings "Show"): everything, military only,
  airliners only, cargo only, private and light, helicopters only, or one
  airline: choose "one airline" in Settings and type its ICAO code (RYR, EZY,
  BAW...). The top bar shows "shown/total" while a filter is on. The list,
  Tab, the radar and the paths all follow the filter.
* **Airline names**: a built-in table of about 150 ICAO codes (UK and
  European airlines, the long-haul carriers seen over the UK, cargo,
  business jet and military operators) gives "Ryanair" for RYR in the bottom
  panel and the detail page, with no lookup needed.
* How the kind is decided: the feed's military flag, then the emitter
  category (A1 light, A5 heavy, A7 helicopter, B1 glider, B6 drone), the
  type code (helicopter and light aircraft lists), and the callsign
  (cargo, business and military operators). A registration used as the
  callsign means private flying.

## New in 0.3.7

* Radar keys: Up and Down set the range (as + and -), Left and Right step
  round the scope to the next aircraft anticlockwise or clockwise (by
  bearing, within the range shown).

## New in 0.3.6

* Defaults: **OpenStreetMap** for the map and **adsb.fi** for aircraft.
  A saved CARTO map choice (gone, see 0.3.4) moves to OpenStreetMap and is
  saved. M still cycles: OpenStreetMap, satellite, topo, dark grey,
  light grey, your packs, none.

## New in 0.3.4

* **CARTO maps replaced**: since September 2026 CARTO answers keyless tile
  requests with a tile saying "API KEY REQUIRED". The Dark and Light maps
  are now Esri's keyless Dark Grey and Light Grey canvases (to zoom 16).
  They cache in new folders (EDARK, EGREY). Delete the old
  `/PICORADAR/CACHE/DARK` and `/PICORADAR/CACHE/LIGHT`, which hold only the
  "key required" tiles.

## New in 0.3.3

* **airplanes.live is feeders only now** (since August 2026 it answers 403
  to everyone else). The default source is now **adsb.fi** (no key, up to
  1 request a second). If airplanes.live refuses, PicoRadar switches to
  adsb.fi by itself and says so. Any other source that answers 401 or 403
  is left alone for 30 minutes rather than asked again and again.

## New in 0.3.2

* The adsb.lol key can be typed on the device: Settings, "adsb.lol key",
  Enter. Enter saves it (an empty box removes it), Esc cancels. Saving
  a key clears any "limit" wait and tries again straight away.

## New in 0.3.1

* **adsb.lol**: without a key it now allows 500 requests a day per internet
  address, then answers "429 Too Many Requests" (which is why it seemed
  never to work: at an update every 8 s the day's allowance went in about
  an hour). PicoRadar now asks adsb.lol at most every 3 minutes without a
  key, and after a 429 waits as long as the server says (Retry-After),
  showing "adsb.lol: limit, wait N min". If you feed adsb.lol from your own
  receiver you can get a feeder key (7,200 a day, one every 12 s): put it in
  `PICORADAR.CFG` as `adsblol_key=...` and it is sent as `x-api-key`.
  For live updates use airplanes.live, adsb.fi or your own receiver.

## New in 0.3.0

* **Paths flown** (P, or Settings): all aircraft, the selected one only,
  or off. Each path keeps the last 48 positions (about 6 to 7 minutes, more
  when an aircraft is slow), every leg coloured by its altitude, so climbs
  and descents show. The selected aircraft's path is thicker. Paths show on
  the radar too, as faint phosphor lines.
* **PSRAM** (the PicoCalc's 8 MB): satellite tiles are held there while they
  decode (up to 256 KB, instead of 72 KB of main RAM), and the finished map
  picture is kept there, so redraws for new aircraft positions don't re-read
  the tiles from the card. PSRAM starts before Wi-Fi (both use PIO); if it
  fails its check, PicoRadar runs without it as before. Settings shows its
  state.
* P now cycles paths; Shift+Tab is "previous aircraft".

## New in 0.2.0

* **Live maps**: tiles are fetched over HTTPS for wherever you are and saved
  to the card (`/PICORADAR/CACHE`), so each tile is downloaded once and the map
  works offline afterwards. OpenStreetMap (the default), Esri satellite, OpenTopoMap,
  and Esri Dark Grey and Light Grey (CARTO until 0.3.4). While a tile loads, the nearest
  lower zoom level is shown enlarged. Packs made by `tools/pfmaps.py` are
  still used first (a `SAT` pack seeds the satellite map, `TOPO` the topo).
* **Radar view** (V): a green phosphor PPI scope centred on home. The beam
  sweeps clockwise, each aircraft lights up as the beam passes and fades over
  about two turns, leaving its last three positions as a fading track.
  Emergency squawks show red. + and - set the range (5 to 250 nm), and the
  sweep time (2 to 10 s a turn) is in Settings.
* HTTPS keep-alive: a screenful of tiles comes over one connection.
* The keyboard is read in two halves, so nothing waits 16 ms for it any more
  (the radar runs at about 15 to 20 frames a second).

It needs no accounts and no API keys:

| What | From | How |
|---|---|---|
| Aircraft | your own ADS-B receiver (readsb, tar1090, dump1090-fa) | plain HTTP on your network |
| Aircraft | adsb.fi (default), adsb.lol (500 a day without a key) | HTTPS, free community feeds |
| Aircraft | airplanes.live | feeders only since August 2026 |
| Route, aircraft details | adsbdb.com | HTTPS |
| Home position | typed in, or a UK postcode (postcodes.io) | HTTPS |
| Home position | Wi-Fi scan (BeaconDB, the open successor to Mozilla Location Service) | HTTPS |
| Home position | internet address (ip-api.com, rough) | HTTP |
| Map | Esri satellite and grey canvases, OpenTopoMap, OpenStreetMap | live over HTTPS, cached on the card; or packed on a PC by `tools/pfmaps.py` |

Licence: 0BSD for PicoRadar's own code (see COPYING). The keyboard, SD card,
FatFs and font code come from simimod / PicoWikiGuide (same author); the LCD's
16 bit colour mode follows PicoC64.

## Build (on evox2)

```sh
cd ~/CLAUDE/pico
tar xzf picoradar-0.6.1.tar.gz            # unpacks to picoradar/
cd picoradar
export PICO_SDK_PATH=~/CLAUDE/pico/sdk-pico
cmake -S pico -B build-pico                # PICO_BOARD defaults to pico2_w
make -C build-pico -j32
# result: build-pico/picoradar.uf2
```

The SDK needs its `lwip`, `mbedtls` and `cyw43-driver` submodules
(`git -C $PICO_SDK_PATH submodule update --init`). Built and tested here
against SDK 2.2.0 with mbedTLS 3.6.2.

PC tests and the headless test harness:

```sh
make test            # JSON / aircraft parser and HTTP reply parser
make pf_host         # runs the app with canned replies and saves screenshots
./pf_host CARD host/fixtures /tmp/shots "w3000 shot:map Tab Enter shot:detail"
```

## The SD card

```
/config_ftp.conf          ssid=, password=, country=GB   (already there if you use PicoC64 / simimod FTP)
/PICORADAR/PICORADAR.CFG      settings (the app keeps it up to date)
/PICORADAR/MAPS/TOPO/       INFO.TXT and Z6.PFT ... Z13.PFT, one pack per zoom level
/PICORADAR/MAPS/SAT/        another map set, and so on
/PICORADAR/CACHE/<MAP>/z/x/y.565   tiles downloaded on the device (128 KB each; kept under
                          the Settings limit; delete freely)
```

`country=` sets the Wi-Fi regulatory domain. Without it the radio uses the
most restrictive worldwide channel set, so a router on channels 12 or 13
won't be seen.

To use your Jetson receiver, set its address in `PICORADAR.CFG`, then choose
source `local` in Settings:

```
local_url=http://192.168.1.50/tar1090/data/aircraft.json
```

(`http://HOST:8080/data/aircraft.json` for dump1090-fa's own web server.)

## Maps

With Wi-Fi the map just works: pick it with M (or in Settings). Each
downloaded tile is 128 KB on the card; a few days' use around home is
typically a few hundred tiles (tens of MB). Delete `/PICORADAR/CACHE` any time.

For areas you'll use without Wi-Fi, or to fill the card in one go, run on the PC (needs Python 3 and Pillow). Downloads are cached in
`~/.cache/pfmaps`, so a second run with other zoom levels or a bigger area
only fetches what's new.

```sh
cd ~/CLAUDE/pico/picoradar
# OS-style topographic map, 120 km around home, zoom 6-11 (about 500 tiles)
python3 tools/pfmaps.py --source topo --lat 51.1124 --lon -0.1831 \
    --radius-km 120 --zooms 6-11 --card ~/CLAUDE/pico/picoradar-card
# street-level detail close to home, added to the same set
python3 tools/pfmaps.py --source topo --lat 51.1124 --lon -0.1831 \
    --radius-km 25 --zooms 12-13 --card ~/CLAUDE/pico/picoradar-card
# satellite, darkened a little so the aircraft stand out
python3 tools/pfmaps.py --source satellite --lat 51.1124 --lon -0.1831 \
    --radius-km 60 --zooms 7-12 --dim 0.8 --card ~/CLAUDE/pico/picoradar-card
```

Then copy `picoradar-card/PICORADAR` to the card (FTP firmware or card reader).
Sources: `topo` (OpenTopoMap), `satellite` (Esri World Imagery), `osm`,
`light` and `dark` (Esri grey canvases). `--from-dir DIR` packs
tiles you already have as `DIR/z/x/y.png`.

Each tile is 128 KB on the card (raw RGB565, so nothing to decode on the
Pico). The tool prints the tile count and size before it starts. Past the
deepest zoom level you have, the map is enlarged from it, up to 4 levels.

Please keep areas modest: these servers are free and run by volunteers or
offered as a courtesy. The tool waits between downloads and never fetches
a tile twice.

## Keys

| Key | |
|---|---|
| Arrows | move the map |
| + / - | zoom |
| Tab, Shift+Tab | next / previous aircraft (nearest first) |
| Enter | details: route, type, owner, altitude, speed, distance |
| Esc | clear the selection |
| F | follow the selected aircraft |
| H | back to home |
| L | list of aircraft by distance (M there: show it on the map) |
| G | home position: type lat,lon or a UK postcode, Wi-Fi scan, IP, map centre |
| S | settings: source, radius, map, labels, rings, units, update rate |
| M | next map set |
| A | labels: all, selected only, off |
| P | paths flown: all, selected only, off |
| C | colour by altitude or by kind of aircraft |
| K | show: everything, military, airliners, cargo, private, helicopters |
| V | map or green radar view, same scale (radar: arrows move it, Shift+Left/Right step round the scope) |
| Shift+H | home at the screen centre for now (fetches around it); H: back home |
| Space | update now |
| ? | help |
| Shift+M | back to the UF2 loader's menu |
| Shift+R / Shift+O | restart / power off |

Colours follow altitude (orange low, through yellow, green, cyan and blue,
to magenta above 40,000 ft). Grey is on the ground; red is a 7500 / 7600 /
7700 squawk or a declared emergency. Each aircraft has a short trail.

## How it works

* `src/tiles.c` draws packs, the cache and enlarged lower zooms;
  `src/tiledec.c` decodes PNG (pngle, streamed) and JPEG (TJpgDec) tiles
  a row band at a time straight into the cache file.
* `src/` is platform independent (the PC harness runs the same code):
  `app.c` (UI), `adsb.c` (a streaming parser for readsb-style JSON, so a
  100 KB reply never has to be held in RAM), `json.c`, `geo.c` (Web Mercator),
  `tiles.c` (the pack files), `fb.c` (RGB565 drawing).
* `pico/` is the PicoCalc side: `lcd.c` (RGB565, only changed rows sent),
  `net.c` (Wi-Fi, DNS, and an HTTP/1.1 client over lwIP's altcp, with TLS
  through mbedTLS, chunked replies handled), `main.c` (keyboard, FatFs with
  fast seek for the big pack files, power).
* The app runs on a 24 KB stack in main RAM: the TLS handshake needs more
  than the 4 KB the SDK gives core 0.
* One request at a time: an aircraft update every 8 s from the internet feeds
  (3 s from a local receiver), with route and detail lookups fitted in
  between when the detail page is open.

## Known limits

* **Not yet run on a PicoCalc.** It compiles and the parsers, HTTP handling
  and screens are tested on a PC, but the Wi-Fi, TLS and LCD code paths
  are only checked on real hardware. Things to watch on first run:
  colours (if red and blue are swapped, the LCD's BGR bit needs flipping),
  TLS handshakes (Settings shows free RAM), and map drawing speed.
* TLS encrypts but does not check the server's certificate (no root
  certificates built in yet).
* A new TLS connection is made for each request (about 1 to 2 s on the
  RP2350); keeping connections open is a possible later improvement.
* Panning or zooming reads the tiles from the card again (the PSRAM copy
  covers redraws of the same view).
* Without PSRAM, RAM is tight while a satellite tile decodes next to an open
  TLS connection (a JPEG tile over 72 KB is skipped). Settings shows free RAM.
* Paths start when PicoRadar first sees an aircraft; there is no history
  from before that.
