# PicoRadar to-do

## Done in 0.5.0
- [x] Clock speed setting: 150 MHz (stock) or 200 MHz (Settings, "CPU clock").
- [x] More than 200 aircraft: "Max aircraft" setting (100 to 800, default 400);
      when full, the nearest are kept and the top bar shows "400+".

## Done in 0.6.1
- [x] Map cache limit (trims the tiles farthest from home) and Clear map cache.

## To check on the device
- [ ] 200 MHz: Wi-Fi (its SPI divider is raised to 3 so it stays near the stock
      speed), PSRAM (re-tunes itself at start-up; Settings shows the speed it
      settled on), LCD at 50 MHz, SD at 25 MHz.
- [ ] How long counting a big cache takes at start-up (thousands of tiles).
- [ ] Free RAM with 800 aircraft while an OpenStreetMap (PNG) tile decodes.
