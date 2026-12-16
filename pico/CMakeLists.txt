# PicoRadar firmware for the PicoCalc (Raspberry Pi Pico 2 W)
#
#   export PICO_SDK_PATH=~/CLAUDE/pico/sdk-pico      (version 2.x)
#   cmake -S pico -B build-pico
#   make -C build-pico -j
#
# makes build-pico/picoradar.uf2
cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PICO_BOARD)
	set(PICO_BOARD pico2_w)		# needs the Wi-Fi chip
endif()
include(pico_sdk_import.cmake)
project(picoradar C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

set(TOP ${CMAKE_CURRENT_LIST_DIR}/..)
include_directories(${TOP}/src ${TOP}/fonts ${TOP}/third_party/fatfs ${TOP}/third_party/pngle
	${TOP}/third_party/tjpgd ${CMAKE_CURRENT_LIST_DIR})

add_executable(picoradar
	main.c lcd.c kbd.c sd.c diskio_sd.c net.c psram.c sound.c
	${TOP}/src/app.c ${TOP}/src/cache.c ${TOP}/src/ships.c ${TOP}/src/kinds.c ${TOP}/src/adsb.c ${TOP}/src/json.c ${TOP}/src/geo.c ${TOP}/src/fb.c
	${TOP}/src/tiles.c ${TOP}/src/tiledec.c ${TOP}/src/font.c ${TOP}/src/inflate.c ${TOP}/src/gfx.c ${TOP}/fonts/fonts.c
	${TOP}/third_party/fatfs/ff.c ${TOP}/third_party/fatfs/ffsystem.c ${TOP}/third_party/fatfs/ffunicode.c
	${TOP}/third_party/pngle/pngle.c ${TOP}/third_party/pngle/miniz.c ${TOP}/third_party/tjpgd/tjpgd.c)
target_compile_definitions(picoradar PRIVATE PICO_STACK_SIZE=0x1000 PICO_MALLOC_PANIC=0
	CYW43_LWIP=1 PNGLE_NO_GAMMA_CORRECTION=1 CYW43_PIO_CLOCK_DIV_DYNAMIC=1)
target_link_libraries(picoradar pico_stdlib pico_cyw43_arch_lwip_poll pico_lwip_mbedtls pico_mbedtls
	hardware_spi hardware_i2c hardware_watchdog hardware_pio hardware_dma hardware_vreg hardware_clocks hardware_pwm)
set_source_files_properties(main.c net.c ${TOP}/src/app.c ${TOP}/src/cache.c ${TOP}/src/ships.c ${TOP}/src/kinds.c ${TOP}/src/adsb.c ${TOP}/src/json.c
	${TOP}/src/tiles.c ${TOP}/src/tiledec.c ${TOP}/src/fb.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wno-unused-parameter;-Wno-format-truncation")
pico_generate_pio_header(picoradar ${CMAKE_CURRENT_LIST_DIR}/psram.pio)
pico_enable_stdio_usb(picoradar 0)
pico_enable_stdio_uart(picoradar 0)
pico_add_extra_outputs(picoradar)
