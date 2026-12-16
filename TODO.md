# PicoRadar to-do

## Done in 0.5.0
- [x] Clock speed setting: 150 MHz (stock) or 200 MHz (Settings, "CPU clock").
- [x] More than 200 aircraft: "Max aircraft" setting (100 to 800, default 400);
      when full, the nearest are kept and the top bar shows "400+".

## Done in 0.6.1
- [x] Map cache limit (trims the tiles farthest from home) and Clear map cache.

## Done in 0.7.0
- [x] Ships from AIS (Open Waters, no account): W, B, ship page, square radar blips.

## Ideas (keyless feeds)
- [ ] Satellites and the ISS from CelesTrak orbit data (passes overhead, on the radar).
- [ ] Weather balloons (radiosondes) from SondeHub.
- [ ] Gliders from the Open Glider Network.

## Checked on the device
- [x] Runs on a PicoCalc with a Pico 2 W at 150 MHz: Wi-Fi, HTTPS, maps, radar,
      aircraft and ships.

## To check on the device
- [ ] 200 MHz: Wi-Fi (its SPI divider is raised to 3 so it stays near the stock
      speed), PSRAM (re-tunes itself at start-up; Settings shows the speed it
      settled on), LCD at 50 MHz, SD at 25 MHz.
- [ ] How long counting a big cache takes at start-up (thousands of tiles).
- [ ] Free RAM with 800 aircraft while an OpenStreetMap (PNG) tile decodes.
- [ ] Ships: RAM for the 300-ship table (about 40 KB, taken on first use) beside
      a tile decode; the 30 s ship update fitting between aircraft updates.
