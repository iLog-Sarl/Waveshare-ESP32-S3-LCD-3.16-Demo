# Graphics demo — Waveshare ESP32-S3-LCD-3.16

*Version française : [README.fr.md](README.fr.md)*

A small PlatformIO (VS Code) project that shows what the Waveshare ESP32-S3-LCD-3.16 board
can do graphically (3.16" 320 × 820 display, used here **in landscape, 820 × 320**).
LVGL 9 user interface, TrueType font rendered on the fly, display refreshed at ~40 frames/s.
The on-screen texts are in French.

Board datasheet (pinout, pitfalls, sources, in French): [docs/CARTE.md](docs/CARTE.md).

The display (pinout, ST7701 init, bounce buffer and pixel clock settings, LVGL binding,
diagnostics) lives in the **[WsLcd316Display](https://github.com/iLog-Sarl/WsLcd316Display)**
library, a separate repository referenced through `symlink://`: that is what a new project on
this board should reuse. This project puts it to the test.

## The three screens

A single button: **BOOT**.

| Gesture | Effect |
|---|---|
| click | action of the current screen |
| double click | next screen (vertical slide) |
| long press (0.8 s) | **freezes the display** (no more automatic changes) / resumes auto-advance |

With no button action for **30 s**, the next screen is shown (the countdown restarts on every
click and every screen change). A **1 px yellow line** on the right edge of the display
shrinks during those 30 s and grows back on every button action. When the display is
frozen, the line disappears and the progress bars stay empty; values keep updating, and
click / double click still work.

1. **World weather**: Veyras, Paris, London, New York, Beijing, Rasht; the list is
   edited in [config/cities.json](config/cities.json) (see [Weather cities](#weather-cities)).
   Then **2 well-known cities drawn at random** from about a hundred, drawn again at every
   update. One card per city: **animated** icon drawn with LVGL primitives (spinning sun, drifting
   clouds, rain, snow, lightning, fog, moon and stars at night), gradient background
   matching the weather, temperature, feels-like, min/max, the city's local time, humidity,
   wind with a direction arrow, pressure, and a chart of the next 24 hours.
   **Next city every 5 s (3.75 s with 8 cities) or on click, with a slide** (a blue bar at
   the bottom shows the time left); every visit starts with the first city. Data from
   Open-Meteo (no API key), every 10 min.
2. **Acceleration & gyroscope** (QMI8658, 100 Hz):
   - X/Y/Z axes in perspective, each **growing in proportion to the acceleration** (± 1 g
     marks), plus the resultant in white;
   - gyroscope: three **symmetric arcs** whose opening follows the angular rate, and the
     curves of the last 3 seconds;
   - bubble level, roll and pitch.
   **Click: gyroscope calibration** (keep the board still for 1 s).
3. **ESP32-S3 system**, four full-width pages that switch at once **every 15 s or on click**
   (a line under the page shows the time left; every visit resumes at the page after the
   last one seen):
   - *Processor*: chip temperature (gauge), chip, cores and frequency, uptime, FreeRTOS
     tasks, last reset reason, radio, versions;
   - *Memory*: SRAM, PSRAM and program space as gauges; flash, largest free block, minimum
     reached, LVGL task stack;
   - *Wi-Fi*: network, signal, IP, MAC, and an **animated chart of the received signal
     (dBm)** over the last 2 minutes, sampled every second even when the page is hidden;
   - *Clock & services*: PCF85063 clock, network time, successful / failed Open-Meteo
     requests, system voltage, and an **analog clock** (local time) on the right.

   Pages no longer slide: sliding an 800 × 236 page meant redrawing it on every frame, which
   was jerky.

## Getting started

1. Install VS Code and the **PlatformIO IDE** extension, then open this folder.
2. Copy `include/secrets.example.h` to `include/secrets.h` and put your Wi-Fi SSID and
   password in it, plus the recovery access point password (`WIFI_AP_PASSWORD`). Without
   this file the board opens its access point at once and the network is entered on its
   page (see [Wi-Fi recovery access point](#wi-fi-saved-networks-and-recovery-access-point)).
3. Connect the board over USB-C, then **Upload** (PlatformIO toolbar) or:
   ```
   pio run -t upload
   pio device monitor
   ```
   If the port does not respond: hold **BOOT**, press **RST**, release BOOT.

The first `pio run` downloads the pioarduino platform (Arduino core 3.3.11 / ESP-IDF 5.5) and
the libraries: run it from VS Code or PowerShell rather than Git Bash.
The `WsLcd316Display` repository must sit in `repos\Arduino\libraries`
(`..\..\libraries\WsLcd316Display` from this folder), for example:

```
repos\Arduino\Démos>      git clone https://github.com/iLog-Sarl/Waveshare-ESP32-S3-LCD-3.16-Demo.git "Waweshare ESP32-S3_LCD_3.16"
repos\Arduino\libraries>  git clone https://github.com/iLog-Sarl/WsLcd316Display.git
```

The build runs in `%USERPROFILE%\pio-build\DemoLCD316` (`workspace_dir`): the xtensa linker
fails on the project path, which contains an accented character (« Démos »).

## Weather cities

The lists live in **[config/cities.json](config/cities.json)**: `cities`, the fixed cities,
and `random`, the pool of the random draw (106 well-known cities across the world):

```json
{
  "cities": [
    { "name": "Veyras",   "country": "Suisse",      "lat":  46.3021, "lon":   7.5362 },
    { "name": "Paris",    "country": "France",      "lat":  48.8566, "lon":   2.3522 },
    …
  ],
  "random": [
    { "name": "Rome",     "country": "Italie",      "lat":  41.8919, "lon":  12.5113 },
    …
  ]
}
```

- `name`: name shown on screen (required); `country`: shown under the name (optional);
  `lat` / `lon`: decimal degrees (north and east positive), sent to Open-Meteo, which also
  derives the city's time zone from them.
- Fixed cities are shown in file order; the first one opens every visit to the screen.
- At most 8 fixed cities (the rest are ignored). Name and country up to 31 bytes each (an
  accented letter counts as 2), otherwise they are truncated; short names fit the card
  better.
- **2 cities drawn from `random`** follow the fixed cities, drawn again at every update
  (every 10 min, or serial command `w`), two different ones each time, with the ESP32's
  hardware random generator. Their dots in the indicator are hollow. A pool city that is
  also a fixed city is left out; at most 200 cities in the pool. The name shown comes from
  the same reading as the weather, so they always match. At 36 px, a name must stay under
  about 268 px to keep clear of the right column (« Johannesburg » is 265 px).
- Time per city: 5 s, shortened so that every city fits in the screen's 30 s (3.75 s for
  6 + 2 cities, 3 s for 8 + 2).
- The file is **embedded in the firmware at build time** (`board_build.embed_txtfiles` in
  `platformio.ini`): upload again after editing it. At startup the serial log lists the
  cities read (`[meteo] 6 ville(s) lue(s) dans config/cities.json : Veyras, Paris, … ;
  106 pour le tirage au sort`).
  A city with no name or invalid coordinates is skipped; if the file cannot be read, the
  screen shows Veyras only and the log says so (`[meteo] ERREUR`).
- `pio test -e native` also checks that the shipped file loads.

## Wi-Fi: saved networks and recovery access point

**Saved networks**: the board keeps in permanent memory (NVS) every network entered on
the access point's page, up to 8, plus the one in `include/secrets.h`.

- The **default network** is tried first, at startup and after a loss.
- If it does not connect (15 s, with up to 2 retries: the router sometimes refuses the
  first authentication of a weak signal), the board scans the channels (~4 s) and tries
  **the other saved networks that are visible**, in list order. Then it starts again.
- A network **connected for more than a minute becomes the default network**: it is the
  one tried first at the next connection. The list is written to flash only when it
  changes (see below).
- Beyond 8 networks, the one least recently used as default is forgotten.

**Recovery access point**:

- **No saved network reachable for 2 min** (at startup or after a loss): the board opens
  an access point **`DémonstrateurESP32-XXXX`**, where `XXXX` are the last 4 digits of
  the MAC address (shown on the Wi-Fi page of the System screen). Password:
  `WIFI_AP_PASSWORD` in `include/secrets.h` ("demonstrateur" without that file). With no
  saved network at all, the access point opens at once.
- **Retest every minute**: the board scans the channels, tries the saved networks that
  are visible, and closes the access point as soon as one connects.
- **Settings page**: join the access point with a phone; the page opens by itself
  (captive portal), otherwise go to **http://192.168.4.1**. It shows the saved networks
  and suggests those seen in the last scan; enter the network name and its password
  (empty for an open network). The board tries the network **before** saving it: if the
  connection works, it adds it as the default network and restarts; otherwise the access
  point stays open and the page shows the error (network not found, password refused).
  Entering a saved network again replaces its password.
- While the page is in use (opened or submitted), the retest waits 2 min: a connection
  attempt moves the radio to another channel and would cut off the phone mid-entry.
- On screen: header Wi-Fi icon in blue, a message when the access point opens, and a box
  with its name and the page address on the Wi-Fi page of the System screen.
- To try it without switching off your router: serial command `a` (access point at once).
  If a saved network is there, the retest finds it a minute later, or 2 min after the
  page was last used.

**Flash writes**: a write disables the cache and the interrupt feeding the display waits
(see Technical choices). The list is therefore written only when it changes: a network
entered on the page (the board restarts right after), or another network becoming the
default. Measured on the board around a write: up to 1.7 ms between two display
interrupts, for a 1.13 ms budget (0.8 to 1 ms usually): a brief image glitch is possible
at that moment, which stays rare.

## PlatformIO configuration

- Platform **pioarduino 55.03.311** (the official `espressif32` registry is still on core 2.x).
- Board `esp32-s3-devkitc1-n16r8`: 16 MB QIO flash, 8 MB **octal** PSRAM (`qio_opi`),
  `default_16MB.csv` partitions, USB CDC on boot.
- Libraries (versions validated by Waveshare): `lvgl/lvgl@9.3.0`,
  `lewisxhe/SensorLib@0.3.1`, `bblanchon/ArduinoJson@^7.4.2`; and
  `symlink://../../libraries/WsLcd316Display` for the display.
- LVGL is configured in [include/lv_conf.h](include/lv_conf.h) (TinyTTF, performance monitor,
  built-in allocator with its 2 MB pool in PSRAM).

## Code layout

```
src/
  main.cpp                task startup, diagnostic serial commands
  input/button.*          click / double click / long press (logic testable on PC)
  input/button_reader.*   button sampled in its own task (5 ms), event queue
  sensors/sensors.*       I2C task: QMI8658 at 100 Hz, PCF85063
  net/network.*           network task: Wi-Fi, NTP → RTC, Open-Meteo requests, access point
  net/wifi_recovery.*     recovery access point timing (testable on PC)
  net/wifi_store.*        saved networks: order, default network, JSON (testable on PC)
  net/portal_page.*       access point settings page (testable on PC)
  weather/weather.*       city lists, random draw, WMO codes, JSON parsing (testable on PC)
  ui/                     theme, animated icons, the three screens
  fonts/                  embedded Montserrat font (generated)
config/cities.json        weather cities (embedded in the firmware)
assets/fonts/             Montserrat-Medium.ttf + OFL license
tools/ttf_to_c.py         regenerates src/fonts/font_montserrat_ttf.c
test/                     Unity tests on PC: pio test -e native

..\..\libraries\WsLcd316Display\   display library (namespace ws316):
  ws316_board.h           board pinout and timings
  ws316_st7701.*          ST7701 init (bit-banged 3-wire SPI) + esp_lcd RGB panel
  ws316_lvgl_port.*       LVGL ↔ display: landscape rotation, render task, lock, backlight, render load
  ws316_diag.*            core 1 latency probe (command d), copy measurement (command p)
```

## Technical choices

- **Landscape in software**: the RGB controller cannot rotate the image. LVGL draws into a
  16-line buffer in SRAM; the flush callback rotates it by 90° and copies it into the frame
  buffer in PSRAM. To flip the display by 180°, call
  `lvgl_port_init(LV_DISPLAY_ROTATION_270)` in `src/main.cpp`.
- **41-line bounce buffers, 14 MHz pixel clock**: the display reads two buffers in SRAM
  that an interrupt fills from the frame buffer in PSRAM. Measured on the board: copying
  41 lines takes ~430 µs. At 18 MHz (Waveshare's value) the display consumes a buffer in
  879 µs; at the slightest interrupt delay, stray vertical bands appear and the image
  shifts by a few millimetres (most visible on the System screen). At 14 MHz (~40 frames/s)
  the interrupt has 1.13 ms. With the 10 lines of Waveshare's demo the margin was only
  0.2 ms (image jumping on animated screens). Without bounce buffers (direct DMA from
  PSRAM) the image jumps all the time: the PSRAM cannot keep up.
  Test details and the method for another panel: WsLcd316Display README.
- **Log and serial commands** (115200 baud): last reset reason (`[boot]`), cities read from
  `config/cities.json` (`[meteo]`), memory and LVGL
  pool usage every minute (`[mem]`), Wi-Fi, time and weather (`[net]`), screen, city and
  page changes and display freeze (`[ui]`). Commands: `n` next screen, `c` click,
  `l` long press (freeze / resume), `f` LVGL performance monitor (frames/s, CPU load),
  `m` memory, `b` last reset reason, `d` every 2 s: core 1 interrupt latency (4 kHz probe)
  and render load (share of core 1, longest pass, pixels copied), `p` duration of a
  PSRAM → SRAM copy, compared with the per-buffer budget, `a` Wi-Fi access point at once,
  `w` weather reading at once (new random draw), `s` Wi-Fi networks seen by the board
  (2.4 GHz only). An internal LVGL error calls
  `abort()`: reboot with a backtrace rather than a frozen screen. On Windows, opening the
  port with DTR/RTS asserted (pyserial's default) may reset the board.
- **TrueType font** (TinyTTF): LVGL's built-in fonts have no accented characters
  (« Pékin », « États-Unis »). Montserrat is embedded as is and rendered at any size; LVGL
  symbols (`LV_SYMBOL_*`) go straight to the built-in fallback font.
- **Light rendering for the display**: the flash (TrueType font) and the PSRAM (frame
  buffer) share the same bus, and rendering that is too heavy delays the bounce buffer
  copy: the image shifts. Hence: no kerning (TinyTTF re-read the font from flash for every
  letter pair); glyph caches large enough, and every screen drawn once at startup with the
  display off (~1.8 s), so that no glyph is rasterized during a screen change; texts
  changed only when they differ; clock hands in tight bounding boxes. The header clock has
  one fixed-width cell per digit, so it no longer moves. Texts that appear later count too:
  the Weather screen also draws, at startup, every glyph of the names and countries in
  `config/cities.json`, random pool included (57 glyphs at 36 px, 59 at 18 px). Without
  it, a drawn city such as « Cuzco » had its letters rasterized during the slide, and the
  image shifted again. Measurements: WsLcd316Display README.
- **LVGL memory in PSRAM**: with libc `malloc()`, every block under 4 KB went to internal
  SRAM (91 KB free once the UI was built); with LVGL's built-in allocator and its pool in
  PSRAM, ~190 KB remain for Wi-Fi and TLS.
- **One task per bus**: I2C and network each have their own task on core 0; the UI reads
  copies of their data and never waits.
- **Button read outside LVGL**: a task samples it every 5 ms and posts events to a queue.
  Read from an LVGL timer, it was only sampled between two renders: on the Motion screen,
  which redraws a lot, the short release of a double click went unnoticed and the double
  click became a click (gyroscope reset).
- **HTTPS without certificate verification** for Open-Meteo: public data, no secret sent;
  a root certificate store would be needed to verify the server.

## Tested on the board

Checked on the board (serial log): clean boot, QMI8658 and PCF85063 detected, ~110 KB of
free SRAM with Wi-Fi, ~5.4 MB of free PSRAM once the UI is built; Wi-Fi connected, weather
for the 6 cities received over HTTPS, NTP time received (`[net]` lines of the log). The
`Wire.cpp … Bus already started in Master Mode` warnings come from SensorLib, which calls
`Wire.begin()` again on the already open bus: harmless.

Checked on the display (2026-12-05): stable image on all three screens (41-line bounce
buffers, 14 MHz pixel clock), double click cycles through the screens.

After moving to WsLcd316Display (2026-12-05), checked in the serial log: same values
(111 KB free SRAM, 41-line copy in 436 µs for a 1130 µs budget), Wi-Fi, weather and NTP
received.

Recovery access point (2026-12-05), checked in the serial log: command `a` → access point
open; retest a minute later → known network seen, connected in 1.6 to 5 s, access point
closed. Core 1 interrupt latency ≤ 1.09 ms throughout (1.13 ms budget).

Saved networks (2026-12-05), checked in the serial log with a temporary build where an
absent network was the default: « pas de connexion » after 15 s, then scan and the other
saved network connected. Connected for a minute → « réseau par défaut, liste enregistrée ».

Random cities (2026-12-05), checked in the serial log: 106 pool cities read, weather for
8 cities received (12 KB), all 8 shown within the 30 s, two different cities at every
reading (command `w`: Panama and Lisbon, then São Paulo and San Francisco, then Stockholm
and Tunis).

Recovery access point, real trigger (2026-12-05), with a test build whose only saved
network does not exist: access point opened at 120.8 s (2 min), retest a minute later (no
saved network visible); the page was then used from a phone: the network entered was not
found and the page said so (« réseau introuvable »). Command `s` showed it is not among
the 4 networks the board sees on 2.4 GHz.

Second network added from a phone (2026-12-05): the page tried it (connected in 1.6 s),
saved it as the default network and restarted; connected in 3 s, again after a power
cycle. Second network then switched off: loss detected, usual network connected 5.3 s
later, and default again a minute later (« liste enregistrée (2 réseaux) »).

Display interrupt latency per screen (2026-12-05, command `d`, 1.13 ms budget): Weather
and System mostly under 1 ms; the Acceleration screen sits at the limit (median 1.14 ms,
max 1.22 ms) without the access point, and reached 1.68 ms with the access point open.

Still to check on the display:

- settings page with a phone: a wrong password (adding a network and the « network not
  found » case have been seen), and the access point box on the Wi-Fi page;
- the image on the Acceleration screen (latency at the budget limit, see above);
- the image at the moment another network becomes the default (flash write);
- the drawn cities' cards (long names next to the right column) and the hollow dots;
- landscape orientation (argument of `lvgl_port_init()`);
- orientation of the IMU axes relative to the display: if the bubble moves the wrong way,
  adjust `kScreenRightAxis/Sign` and `kScreenUpAxis/Sign` in `src/ui/screen_motion.cpp`.
