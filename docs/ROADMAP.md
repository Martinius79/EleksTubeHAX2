# EleksTubeHAX2 – Roadmap

Living work plan for the ESP-IDF rewrite. Work through it top to bottom; tick boxes as tasks are
finished and note anything surprising under *Progress log*. Architecture decisions live in
[DECISIONS.md](DECISIONS.md) – change a decision there first, then update this plan.

**Current focus:** Phase 8 – new features; everything that needs the other clocks (open checks of
Phase 7) waits until February 2027
**Reference hardware:** IPSTube H401/H402 Gen1 (ESP32, 8 MB, no LED stripe, with Q1 transistor)
**Predecessor:** [EleksTubeHAX v1](https://github.com/aly-fly/EleksTubeHAX) – hardware knowledge
source (`include/GLOBAL_DEFINES.h`, `src/ChipSelect.cpp`, `src/Clock.cpp`, `docs/Hardware *`)

Task format: `- [ ] ID – task` · *Done when* = acceptance criterion · *Needs* = dependency.
Tasks marked 🔌 need physical hardware; everything else can be done without a clock.

---

## Phase 0 – Project skeleton 

- [x] **P0.1** – Toolchain: ESP-IDF (current stable) via EIM, VS Code ESP-IDF extension, `gh` CLI.
  *Done when* `idf.py --version` works in the ESP-IDF PowerShell.
- [x] **P0.2** – Repo layout: `main/`, `components/`, `web/`, `tools/`, `test/host/`, `docs/`,
  `partitions/`, `sdkconfig.defaults` + `sdkconfig.defaults.<target>`.
  *Done when* an empty `app_main` builds for esp32, esp32s2, esp32s3, esp32c3.
- [x] **P0.3** – Image variants (chip × flash) via `variants/<variant>.sdkconfig` and one
  partition table per flash size (see D-016, D-017). Build helper `tools/build.py <variant>`.
- [x] **P0.4** – `.gitattributes` (LF; CRLF for `*.cmd`/`*.bat`), `.gitignore` for `build/`,
  `managed_components/`, `sdkconfig`, `web/node_modules/`, `web/dist/`.
- [x] **P0.5** – Licence & attribution: GPL-3.0 kept, `NOTICE.md` naming SmittyHalibut,
  aly-fly and all EleksTubeHAX contributors; SPDX headers in source files.
- [x] **P0.6** – `AGENTS.md` / contributor rules (language, git rules, build vs. flash policy).
- [x] **P0.7** – CI (GitHub Actions, `espressif/esp-idf-ci-action`): build matrix of all
  variants, host tests (P0.8), web UI build (P4.6). Artifacts per variant.
- [x] **P0.8** – Host test harness: components built for the `linux` target with Unity,
  run by `idf.py --preview set-target linux` + `ctest`/test runner in CI.
  *Done when* one dummy test runs locally and in CI. (Local: WSL via `tools/wsl_test.sh`.)
- [x] **P0.9** – Coding style: `.clang-format`, `.editorconfig`; naming conventions in AGENTS.md.

## Phase 1 – Clock-face image format (`.etf`) 

- [x] **P1.1** – Write the format spec `docs/FORMAT_ETF.md`: header (magic, version, w/h,
  glyph count, glyph table with offsets), encodings `RAW565`, `RLE565`, `PAL8_RLE`,
  `DEFLATE565`, `DEFLATE_PAL8` (D-020), per-glyph encoding, glyph codes = Unicode code points.
  Glyphs 0–9 required; optional `:`, blank, AM/PM, icons.
- [x] **P1.2** – C decoder component `components/etf`: streaming, line by line into a caller
  buffer (no full frame needed), bounds-checked against corrupt files. Inflate via ROM `tinfl`
  on target; the `linux` host build has no ROM → vendored miniz `tinfl` (MIT) behind the same
  small interface. Verify `esp_rom_crc32_le` against the zlib CRC test vector.
- [x] **P1.3** – Python encoder `tools/etf/` (Pillow): resize, quantise, choose the smallest
  encoding automatically, CLI `etf encode <dir|images> -o face.etf --size 135x240`.
- [x] **P1.4** – Test images (solid, gradient, noise, >256 colours, exactly 256 colours, 1px
  details) generated deterministically in `test/tools/test_etf.py` – no binary files in git.
  Golden `.etf` fixtures for the C decoder are produced from them in P1.2. Transparency
  (`HAS_KEY`) is specified but not yet produced by the encoder.
- [x] **P1.5** – Host tests: round trip encoder→decoder pixel-exact (lossless modes),
  corrupt/truncated file handling, size budget report per encoding.
- [x] **P1.6** – Encode the generated faces (P1.7) to `.etf` in both sizes (135×240, 80×160);
  record sizes per encoding in the progress log. v1 faces are not shipped (D-018).
  *Done when* the built-in faces fit and the smallest-encoding choice is documented.
- [ ] **P1.7** – Clock-face generator `tools/facegen`: procedural styles rendered from geometry
  only (no source images), parameters for colour, stroke width, size, digit shapes.
  Styles `nixie` (glowing wire, hex anode mesh, unlit cathodes) and `minimal` (flat amber,
  embedded fallback) exist; `facegen.py build` renders and encodes all built-in faces.
  Next: more styles (7-segment, VFD, neon, flat/minimal), optional font-based digits (only fonts
  with a free licence), direct `.etf` output, later the same generator in the web UI (P4.7).
  Generated images are CC0-1.0 (D-019).
  Later styles: "Matrix" digits (green glyph-rain look, digits built from falling characters).
  New reference photos of the user's IN-14 clock (LEDs off) after 2026-12-08 → refine `in14`.
  Rework the `neon` "classic" shapes: they reuse the `minimal` skeletons with a thin glow, so
  `neon-blue` / `neon-pink` look like coloured `minimal` faces on the panels (user test
  2026-12-04; removed from the clock). Wanted: own curved tube shapes, thicker tube with a bright
  core and a strong halo, electrodes at the tube ends, mounting clips, dark blockout where the
  tube passes behind itself. Until then only `neon-outline` is shipped as neon face.
- [x] **P1.8** 🔌 – *Not needed any more: software dimming by light with dithering (D-035),
  accepted by the user 2026-12-13.* Original task: Face sets for software dimming: on clocks without hardware dimming (IPSTube
  Gen1 without Q1, other boards with `disp.hwdim` off) the generated faces look bad at low
  levels (user test 2026-12-10): scaling the pixels in RGB565 turns glows, halos and soft edges
  into coarse bands and dark fringes. Generate separate sets without such edge effects (hard
  edges, flat or few colour steps, no halo / glow falloff) for these clocks, and decide how a
  clock gets them (own names, shipped in the storage image of such boards, or chosen in the web
  UI). Check on the panels at 10–30 % software dimming, not on a monitor. *Needs* P1.7.

## Phase 2 – Board abstraction & display 🔌

- [x] **P2.1** – `components/board`: profile struct (chip, display type/size/offsets/colour
  order/inversion, SPI pins + freq, CS backend + pins, enable/dimming pin + mode, LED pin/count,
  input type + pins, RTC type + pins, buzzer, digit order). Profiles as const table.
- [x] **P2.2** – Profile `ipstube_gen1` from v1 data (see *Hardware notes*).
- [x] **P2.3** – Profile selection: NVS key `board.profile`; compile-time default per variant
  (`CONFIG_BOARD_DEFAULT_ID`); API `board_save_id()`. Console command `board set <id>` → P4.4.
- [x] **P2.4** – `components/display`: `esp_lcd` SPI panel IO, ST7789 driver, init of all six
  panels, CS backend interface with `gpio` implementation (`hc595`, `i2c_expander` later).
- [x] **P2.5** 🔌 – Draw a test pattern on each digit, then a decoded `.etf` glyph per digit.
- [x] **P2.6** 🔌 – Benchmark: decode + transfer time per digit and encoding, free heap,
  largest free block. Record in progress log.
- [x] **P2.7** 🔌 – Rendering spike: LVGL (6 displays, partial buffers) vs. own compositor.
  Criteria: RAM on ESP32 without PSRAM, flash size, frame time, effort for text/menu.
  Write result as decision D-010.
- [x] **P2.8** 🔌 – Display brightness: LEDC PWM on the enable pin (Q1 transistor), panel
  on/off. Software alpha dimming as fallback for boards without hardware dimming.

## Phase 3 – Clock core 🔌

- [x] **P3.1** – `components/config`: typed NVS access, schema version + migration functions,
  defaults, change events via `esp_event`, delayed write (debounce like v1 `markDirty`).
  Host tests for migration.
- [x] **P3.2** – `components/timekeeping`: SNTP, POSIX TZ via `setenv/tzset`, embedded
  IANA→POSIX table (generated by script from tzdata, host-tested), time source state.
  (SNTP is started by the network component in P4.1; check newlib TZ parsing on hardware.)
- [x] **P3.3** – RTC drivers behind one interface: `ds1302` (3-wire), later `ds3231`,
  `rx8025t`, `none`. Read on boot, write after successful SNTP sync. (`components/hwclock`;
  verify on hardware.)
- [x] **P3.4** – `components/backlight`: `led_strip` (RMT), effects (off, constant, rainbow,
  pulse, breath), intensity, configurable direction per profile (v1 TODO). (Verify on hardware.)
- [x] **P3.5** – `components/input`: own gesture recognition instead of `espressif/button`
  (debounce, 1-3x click, hold after n clicks, hold-repeat, all timings configurable), GPIO
  polling driver for button boards. One-button scheme for IPSTube: see P3.8.
- [x] **P3.6** – `components/modes` + mode manager (state machine) and the **clock mode**
  (12/24 h, blank leading zero, face selection).
- [x] **P3.7** – Night mode: times and levels (TFT + backlight) in NVS; manual changes during
  the night persist until the next day period (v1 TODOs: no hourly reset, backlight adjustable).
- [x] **P3.8** – On-device menu for the settings above (D-022): tree with submenus, click = next,
  hold = OK with hold progress bar, live preview (faces, brightness, light), Back / timeout
  restores. Two renderers chosen by the hidden setting `menu.style` (console now, REST later):
  tiles (default) and the text strip with scrolling labels. Clock shortcuts: click = next face
  (name shown), double click = backlight on/off (since D-036: LEDs off, all off, on), hold = menu.
  *Done when* the IPSTube runs as a standalone clock without WiFi config (RTC time).

## Phase 4 – Network, setup, REST & web UI 🔌

- [x] **P4.1** – `components/net`: WiFi STA with reconnect/backoff, status events, SNTP with
  up to three servers (+ optional DHCP server), settings live. The status icon on the display
  moved to P4.2.
- [x] **P4.2** – Provisioning: SoftAP + captive portal (DNS redirect) when no credentials or
  after 2 min offline, setup hint on the displays. Improv-WiFi over serial moved to P5.4 (only
  needed by the web flasher); a permanent WiFi status icon needs compositing over the face
  (P8.2).
- [x] **P4.3** – mDNS `elekstube-<mac3>.local`, device ID scheme as in v1
  (`lower(name)-<last3MACbytes>`).
- [x] **P4.4** – `esp_console` CLI over UART/USB-CDC: `wifi`, `board list/set` (P2.3), `config get/set`,
  `face`, `reboot`, `bench` (v1 TODO "config via serial terminal"). Grown with the phases:
  also `tz`, `time`, `heap`, `face put/rm/test`; UART, USB-Serial-JTAG or USB-CDC by sdkconfig.
- [x] **P4.5** – REST API (`esp_http_server`): `/api/status`, `/api/config` (GET/PATCH,
  schema), `/api/faces` (list/upload/delete; select via `clock.face`), `/api/wifi`,
  `/api/system`. Spec in `docs/API.md`. Auth: optional password (D-023). `/api/ota` moved to
  P5.1.
- [x] **P4.6** – Web UI `web/` (Preact + Vite + TypeScript), responsive, gzip, embedded in the
  app (`components/webui`, updated with every firmware); built in CI.
- [x] **P4.7** – Face upload in the browser: canvas resize to the device size, JS `.etf`
  encoder (decodes pixel-identical to Python; byte identity is impossible because DEFLATE
  output differs between zlib implementations), validated against `test/host/fixtures` in CI,
  preview, upload.
- [x] **P4.8** – Face storage management on LittleFS: quota, delete, at least one face always
  present (fallback `minimal` is already embedded, D-021); ship default faces in the initial
  storage image (`tools/storage_image.py --default`; attaching it to releases is part of P5.5):
  nixie-glow, in14, nixie-mesh, neon-outline, vfd, seg7-block-red, seg7-block-bw; 4 MB layouts
  only nixie-glow, neon-outline, vfd and the two seg7-block faces.
- [x] **P4.9** – Timezone: picker in the web UI (`/api/timezones`, grouped by region) and the
  browser's own zone with one click; IP geolocation dropped (D-024).

## Phase 5 – OTA, web flasher, robustness 🔌

- [x] **P5.1** – OTA via web upload (`esp_ota_ops`) with app rollback (mark valid after
  successful boot + display init). REST `POST /api/ota`; the web UI page follows in P4.6.
- [x] **P5.2** – OTA pull from GitHub Releases (`esp_https_ota`, manifest per variant,
  version check, opt-in auto update), D-027. Checked with `v0.0.1` to `v0.0.4`.
- [x] **P5.3** – Safe mode: boot counter in RTC memory/NVS; after 3 failed boots start only
  AP + web UI, peripherals off, offer profile selection (D-026).
- [x] **P5.4** – Web flasher on GitHub Pages (ESP Web Tools): manifest per variant, clock
  choice before flashing (v1 TODO "flash from the browser"). Split off:
  - [ ] **P5.4b** – Improv WiFi over serial after flashing (moved here from P4.2). Needs the
    console UART to recognise Improv frames, i.e. an own input loop instead of the linenoise REPL
    (loses line editing / history) – decide first. Until then WiFi is set up via the setup network.
  - [x] **P5.4c** – Board profile chosen in the installer for variants shared by several clocks
    (an NVS image with `board/profile` per clock, flashed on new installs) – with Phase 7.
- [x] **P5.5** – Release workflow: tag → CI builds all variants → GitHub Release + Pages update;
  per flash size a storage image with the default faces (`tools/storage_image.py --default`);
  the ELF files are kept with the release (needed to decode core dumps, P5.7). The Pages
  part moved to P5.4.
- [x] **P5.6** – Factory reset (long press at boot + API + console), D-025.
- [x] **P5.7** – Core dump partition + `/api/system/coredump` download.
- [x] **P5.8** 🔌 – Long-run test setup: serial log capture with timestamps, periodic heap /
  uptime / reset-reason / WiFi stats over console or REST, crash + core dump collection.
  *Done when* a clock can run unattended for days and a report shows resets and heap trend.
- [ ] **P5.9** 🔌 – IPSTube Gen1 flash tuning: with the P5.8 setup try faster SDK settings
  (DIO 80 MHz, QIO/QOUT, flash/SPI timing options) and check for stable operation over days.
  Result updates D-016 and the `esp32-8MB-dio` variant. *Needs* P5.8.
- [x] **P5.10** 🔌 – Remote log: last lines across crash restarts (`GET /api/log`, web UI), optional
  syslog server (D-033). *Done when* the lines before a crash were read from a clock over WiFi.
- [x] **P5.11** 🔌 – Backup and restore on the web installer page: save the whole flash as a file
  before the install, write it back later. *Done when* a clock was backed up, flashed and restored
  from the browser, among them one without an auto-reset circuit (IPSTube).
- [x] **P5.12** 🔌 – Hardware (RTC) watchdog that restarts a clock that hangs (D-040). *Done when*
  a clock restarted by itself after the console command `crash hang`, with the log kept.

## Phase 6 – Home Assistant 🔌

- [x] **P6.1** – `components/mqtt_ha` with `esp-mqtt` (TLS optional), broker config via web UI.
- [x] **P6.2** – HA discovery (light, select, number, switch, sensor) – check v1 entity set
  and keep `unique_id`s compatible where sensible.
- [x] **P6.3** – One JSON state topic per device, batched updates (v1 TODO).
- [x] **P6.4** – Commands mapped onto the same internal API as REST (no duplicate logic).

## Phase 7 – Remaining boards (one task = profile + missing drivers + hardware test)

| ID | Clock | Image variant | New parts needed |
|----|-------|---------------|------------------|
| P7.1 | EleksTube (orig.) | esp32-4MB | `hc595` CS backend, `ds3231` |
| P7.2 | EleksTube Gen2 | esp32-4MB | – (different pins) |
| P7.3 | PunkCyber | esp32-4MB | – (= EleksTube, reversed digits) |
| P7.4 | NovelLife SE | esp32-4MB | `rx8025t`, APDS9960 input (gain 1×, fake ID), buzzer |
| P7.5 | DEsign | esp32-4MB | ST7735S 80×160 BGR, touch input, buzzer, `ds3231` |
| P7.6 | Xunfeng | esp32s2-4MB | S2 variant, reversed digits |
| P7.7 | MarvelTubes | esp32s2-16MB | S2 fake MISO/CS pins, SPI 20 MHz, `rx8025t` |
| P7.8 | MarvelTubes Gen2 | esp32-16MB | no RTC, SPI 20 MHz |
| P7.9 | MarvelTubes Mini | esp32c3-4MB | `i2c_expander` CS + dimming, ST7735 80×160, USB-CDC |
| P7.10 | IPSTube S3 | esp32s3-8MB | S3 pins, CGRAM offset, no RTC |
| P7.11 | BeFunS HG6 | esp32-8MB-dio | ST7735 80×160, `ds1307` (XL1307), 3 buttons, no hardware dimming |
| P7.12 | Rotrics Nextube | esp32-16MB | not in v1, new board: ST7735, `pcf8563` RTC, 3 touch pads, SHT30 (temperature / humidity), speaker, microphone |

P7.12 is a wish of the owner. Pins are known from two free projects (both MIT):
[previoustube](https://github.com/previoustube/previoustube) and
[Nextube-Remaster](https://github.com/MrToast99/Nextube-Remaster). The owner has one and
can test from February 2027. To settle first: whether the image (panel 80×160) can stay shared with
the MarvelTubes Gen2 (the Nextube has PSRAM).

SI HAI is not supported in v2. Each board without owner hardware is released as
"community tested" until confirmed.

## Phase 8 – New features (from v1 `TO-DO.txt`)

- [x] **P8.1** – Change face directly with left/right; face selection first in menu.
- [ ] **P8.2** – Animated menu on top of the tile renderer of P3.8: animated arrow / selection,
  transitions, icons per entry. Switchable off for purists (`menu.style` or an extra setting).
  Builds on the pure menu logic (`components/menu`), only the renderer changes.
- [ ] **P8.14** – Menu language and own labels: choose a language, or replace the labels with a
  file on the storage partition (or compiled-in tables). Needs the font to cover the characters
  (umlauts, other scripts), a fixed encoding (UTF-8) and fallbacks for missing glyphs; the
  menu labels are already kept in one table in `main/ui.c`. Low priority (user request).
- [x] **P8.3** 🔌 – Four-digit mode (`00:00_`, `_00:00`, blinking colon, AM/PM variants).
  Checked on a clock: colon, AM / PM, `_00:00`, own image set with and without `blank.png`.
  The signs made from own images are not right for every set yet, see P8.16.
- [ ] **P8.16** – Test the signs made from uploaded digits (`web/src/signs.ts`: blank tube, colon,
  AM / PM) with many image sets. With some colour values the detection is still wrong (reported by
  the owner; collect the sets and values). To cover: dark, pale and multicoloured digits; light,
  coloured, textured and photo backgrounds; digits with a glow, a shadow or an outline; thin and
  very thick strokes; JPEG noise; all panel sizes; with and without `blank.png`. Known: a
  `blank.png` in another colour than the background of the digits gives the signs a halo in that
  background colour, and the wrong colour. The thresholds (`CORE`, `SHARP`, `DIM`, `SAME`, `FLAT`)
  were set with the generated faces and one real set only. Turn the failing cases into tests.
- [ ] **P8.4** 🔌 – Date mode (switchable / timed rotation; small date digits variant).
  Switchable and alternating are built (`date.*`) and checked on a clock; dots were
  tried and dropped; open: small digits (weekday, full year).
- [ ] **P8.5** – Countdown mode (target date, rotation with clock); when it expires, trigger the
  same signal actions as the alarm (P8.6).
- [ ] **P8.6** 🔌 – Alarm and signal actions, shared by alarm, countdown end and timers:
  - sound: uses the sound output of P8.17;
  - light: flash or pulse the displays (brightness / inverted face) and the backlight LEDs in
    selectable patterns; alarm indicator on the display;
  - snooze / stop via button, REST and Home Assistant. Try out on boards with buzzer
    (NovelLife SE, DEsign) and on boards with only light.
  - notification: Home Assistant (and REST) makes the backlight LEDs flash in a chosen colour
    for a few seconds (e.g. blue when the doorbell rings), then the effect returns.
- [ ] **P8.17** 🔌 – Sound output (wish of the owner), used by alarm, countdown and hour chime:
  - buzzer via LEDC: tones and simple melodies. An *active* buzzer may only manage on / off
    patterns – try each board. In the board profiles: NovelLife SE, DEsign, BeFunS HG6.
    MarvelTubes and MarvelTubes Gen2 have one too, pin unknown; on the MarvelTubes Mini v1 names
    GPIO5, not confirmed;
  - audio codec NAU88C22 with speaker driver via I2S, set up over I2C: MarvelTubes Gen2 (pins in
    the v1 hardware notes; the bit clock is GPIO0, the boot pin) and MarvelTubes (pins unknown).
    Check that a speaker is fitted. The board profile gets an `audio` section;
  - speaker behind an analogue amplifier (LTK8002D) on the DAC, GPIO25: Nextube, once it is
    supported (P7.12);
  - first short sounds from the storage partition with a volume setting and a test button, then
    maybe music (file or web radio: check RAM, CPU time and the WiFi load first).
  *Done when* a buzzer board and a codec board play a sound started from the web UI.
- [ ] **P8.18** 🔌 – Microphone (wish of the owner): spectrum analyser across the six displays, level
  meter, backlight effects that follow the music, maybe clap to switch. Known from v1: DEsign
  (amplifier LM386, ADC on GPIO36) and NovelLife SE (GPIO35); from other projects: Nextube (ADC on GPIO35, P7.12). Look for more on the other boards.
  The sound is only analysed on the clock, never stored or sent; off by default.
  *Done when* a clock shows a live spectrum without disturbing time, WiFi and web UI.
- [ ] **P8.19** 🔌 – Stacked seconds: HH:MM on four tubes, both digits of the seconds on top of each
  other on the fifth, so the sixth is free. Seen as a proposal for v1
  ([PR 194](https://github.com/aly-fly/EleksTubeHAX/pull/194), not merged). The free tube shows
  one or more small items: AM / PM, date or weekday, temperature, values from Home Assistant
  (shares the tile with P8.7, the small digits with P8.4). Scale the digits of the active face
  at runtime. Lessons from the v1 review: a cache of all ten small digits (150 KB) does not fit
  into RAM, scaling two whole images every second took 215 ms, and software dimming has to cover
  the small digits as well.
  *Done when* it runs on a 135×240 and an 80×160 clock, and is set from web UI, menu and MQTT.
- [ ] **P8.20** 🔌 – Photos and screensaver (wish of the owner): show own pictures, one per tube or one
  across all six, as a slide show. Starts after a time without a button press, at set times, or by
  REST / Home Assistant; the time comes back with a button and, if wanted, every few minutes.
  The web UI cuts and converts the pictures as it does for faces. To settle: room on the 4 MB
  clocks, and the gap between the panels in a picture across all six. Shares start and end with the
  "Matrix" screensaver (P8.12), so build that part once.
  *Done when* a clock changes between time and pictures by itself and stays readable as a clock.
- [x] **P8.21** – A face from one picture with all digits (wish of the owner): the web UI finds the
  digits, tells which is which and cuts them, `web/src/sheet.ts`. Works for digits on an even
  background and for finished images side by side, with or without a gap. Wrong digits can be changed
  by hand. Open: lines between the images, digits that touch or overlap.
- [x] **P8.15** 🔌 – More backlight effects (chosen by the owner): gradient (colour to colour 2),
  nixie glow, colour wave, seconds (a light steps from tube to tube), digit flash (a tube lights
  up when its digit changes), candle, sparkle, scanner, duo scanner, and the hour chime (a rainbow
  runs across at every full hour, over any effect). Tubes and LED stripe are separate zones with
  speed and direction (D-034). Visual check of the reworked effects open.
- [ ] **P8.7** – Info/weather tile on one digit (provider TBD, D-012).
- [ ] **P8.8** – Web UI as PWA (replaces the mobile app idea).
- [ ] **P8.9** – Face catalogue on GitHub Pages, download directly from the clock.
- [ ] **P8.10** 🔌 – Animated digit transitions, first experiment: split-flap ("airport board")
  flip – the old digit's top half folds down over the new one. Compute frames at runtime from
  the decoded rows (vertical squash of the top/bottom half, darkening as the flap turns), no
  extra face data. Then fade, slide, roll. Budget from the P2.6 measurements (decode + SPI time
  per frame, 6 digits); decide whether some styles need pre-rendered frames (would be an `.etf`
  minor-version extension, see FORMAT_ETF.md section 10).
- [ ] **P8.12** 🔌 – "Matrix" screensaver: falling green character rain across all six displays
  (time-out or night mode), digits of the time briefly emerging from the rain; runtime-rendered
  from a small glyph set, no stored frames.
- [ ] **P8.13** 🔌 – Scrolling text across the six displays (messages, date, notifications via
  REST/MQTT) in selectable fonts rendered by `tools/facegen` or at runtime – among them the
  Varisymbol 14-segment font (letters A–Z, digits, a few symbols), 7-segment, minimal, nixie.
  Needs letter glyphs (Unicode codes in `.etf`, FORMAT_ETF.md 4.1) and smooth per-column
  scrolling (P2.6 timing).
- [ ] **P8.11** 🔌 – Animated boot logo across all six displays (e.g. EleksTubeHAX2 wordmark
  sweeping or assembling), shown while WiFi/time come up; skippable, off via setting. Assets
  generated by `tools/facegen` (CC0) like the faces.

## v1 → v2 migration (part of release 2.0)

- [ ] **M.1** – User guide: flash once via web flasher (full image, new partition table),
  re-enter settings, convert own BMPs via web UI or `tools/etf`.
- [ ] **M.2** – Notice in the v1 README pointing to v2; v1 stays in maintenance mode.

---

## Hardware notes – IPSTube Gen1 (reference board, from v1)

| Function | GPIO / value |
|----------|--------------|
| SPI MOSI / SCLK | 32 / 33, 40 MHz, no MISO |
| DC / RST | 25 / 26 |
| CS per digit (sec-ones → hour-tens) | 15, 2, 27, 14, 12, 13 (direct GPIO, active level see v1 `DIGIT_CS_ACTIVE_LEVEL`) |
| Display enable / dimming | 4 – LEDC PWM 20 kHz, 8 bit, via Q1 transistor |
| WS2812 backlight | 5, 6 LEDs |
| Button (only one) | 0 (BOOT) |
| RTC DS1302 SCLK / IO / CE | 22 / 19 / 21 |
| Panel | ST7789 135×240, BGR, RAM offset (52, 40), inverted, SPI mode 3 (verified 2026-11-30) |
| Flash | 8 MB Winbond external – **DIO 40 MHz** (v1 finding, only this board; re-test in P5.9) |
| Quirks | No panel re-init after power-off (v1 `TFT_SKIP_REINIT`); GPIO2/12 are strapping pins |

## Progress log

<!-- Newest first. Date – task ID – note (measurements, surprises, follow-ups). -->

- 2027-01-02 – P8.16 signs in the look of the digits – The owner rated the signs of the 51 v1 sets: 50
  good, one wrong, with remarks. Wrong was a tube with thin wires and a glow that reaches the whole
  panel: the wires were removed as rests and the glow stayed. On dark tubes a wire is now known by its
  step to the surroundings, and the soft haze is taken off. From the remarks: the strokes behind a mesh
  are measured with its gaps closed, so colon and letters have their width and glow; signs of
  multicoloured digits are cut out of the digits; digits made of separate dots get AM / PM in 5x7 dots.
  Compared old and new on the v1 sets, the 28 AI sets and a quarter of the IPSTube sets. Time per set
  0.9 to 1.3 s on a PC. Known limits as before, and short pieces of a wire are missing where nearly all
  digits light it.
- 2027-01-02 – P5.12 done, `crash hang` on a clock – MarvelTubes Mini (ESP32-C3) with `main`
  (432da85, CI image over OTA, settings unchanged): restart by the RTC watchdog about 27 s after the
  command (`RTCWDT_SYS_RST`), REST API back after 32 s. The log from before the hang was kept, the
  new start says `HANG (hardware watchdog)` and counts as crash 1 of 3 for safe mode. The IPSTube
  cannot run this test: its USB works only in download mode, so there is no console and no boot log
  over USB either. Not tried: a hang of both cores on a dual-core chip. The cause of the IPSTube
  outage below stays open.
- 2027-01-02 – P8.21 done: a face from one picture with all digits – A single picked picture that is
  no sign is cut in the browser. An exact grid of panel-shaped images is tried first, then the gaps
  between the digits, then the most even grid. Averages of our own digits in 4×6 fields (240
  characters) decide between 0-9 and 1-9, 0; other orders must fit clearly better. Tried with all 28
  sheets from the image AI (all right, with the colon) and with the 51 sets of the v1 project glued in
  six ways (all digits right; 4 sets with handwritten or floating digits are centred anew). Of the
  IPSTube sets, many with photos or figures instead of digits, about 80 % came out in the right order.
  A wrong order is mostly, not always, announced as a guess, so each image has a field to change its
  digit. A small neural network told single digits apart better (80 instead of 60 % on the v1 sets)
  but not the order, so it was not used. 1.7 s per picture on a PC, web page 38 KB compressed. Checked
  in Edge against a simulated clock, not on a clock yet. Nextube (P7.12): one is there, from February.
- 2027-01-02 – P8.16 blank tube without rests of the digits – Tried with 609 sets in both old and new
  code: the 51 sets of the v1 project, 28 from the image AI, 530 of the IPSTube community (only on the
  PC of the owner, D-018). The blank tube was the weak part: the darkest digit per pixel left rests
  where all digits cover a spot (flip clock, neon in many colours, soap bubbles), and shadows on a
  background of medium brightness. Now a background in one colour is recognised at the frame, unless
  there is a structure behind the digits (a mesh, unlit segments: more than 8 % of the tube, rests at
  most 7.5 %), and rests are found by the weakest step between neighbouring pixels, as an edge of a
  digit is missing in some other digit. Cracked strokes no longer give thin signs. Time per set 0.45
  to 0.9 s on a PC. Known limits: photos that differ per digit have no common tube, and a picture that
  is the same behind all digits but covers little of the tube is lost (2 sets seen); an own
  `blank.png` helps. The owner's check of the sets is open.
- 2027-01-02 – P5.12 RTC watchdog, a real hang not yet tested – An IPSTube Gen1 on v0.0.4 stopped
  after 13 h: displays dark, LEDs at their last colour, no network, no core dump; a power cycle
  helped. Cause unknown; its image is DIO 40 MHz like v1. Dark displays rather point to a reset
  that did not boot again (flash or supply), which this watchdog cannot end. New component
  `watchdog`, console command `crash hang`. Over OTA on that clock: confirmed after 30 s, runs past
  the 30 s timeout, app +864 bytes, free heap unchanged (131 KB). Follow-up: `crash hang` over USB;
  if the clock stops again, read its boot log over USB.
- 2027-01-02 – Clock faces from an image AI, P7.12 and P8.20 added – Wish of the owner:
  `docs/FACE_PROMPTS.md` has 28 ready prompts with instructions, each for one sheet with all digits,
  and `tools/face_sheet.py` cuts the sheet into the images the web UI takes. All prompts tried
  with Z-Image-Turbo on a PC: 28 of 28 sheets with the right digits, all cut, as `.etf` 166 KB on
  average at 135×240 (46 to 255) and 66 KB at 80×160. Words such as "clock" or "cell" in the prompt
  lead to housings and frames. Not tried: other AIs, the faces on a clock. Their colon and blank
  come from the sheet, so without these two they are test material for P8.16. New on the list:
  Nextube (P7.12), photos and screensaver (P8.20).
- 2027-01-02 – P5.4c and P5.8 done, P8.17–P8.19 added – Confirmed by the owner: the install from the
  web installer worked and that clock logs its stored profile, and the long-run recording (12 clocks,
  four days, no crash) is enough. So P5.9 is no longer blocked. New on the list: sound output,
  microphone, stacked seconds. The sound part of P8.6 moved to P8.17. Hardware facts come from the
  v1 notes, nothing was tried on a clock yet. The other clocks are out of reach until February 2027.
- 2027-01-01 – P5.5, P5.2 release `v0.0.4` – Brings the signature fix below. 59 files, all jobs green.
  Both IPSTubes updated from Home Assistant, 1.4 MB in 25 s each, confirmed after 30 s. The one with
  the fix loaded manifest and image at the first try although no cache held them (asked without a
  signature before: 618). The other one came from `v0.0.1`, whose old code needs the cached image, so
  it went second. Clocks check once a day, so a new release can take a day to show up in Home
  Assistant; "check" on the Firmware page asks at once. Open: the automatic install at night.
- 2027-01-01 – P5.2 online update: signature lost in the redirect – `v0.0.3` did not cure the
  `HTTP 618` of the entry below: a clock with that code got it three times in a row, while a PC could
  load the same file. Real cause, in the firmware since P5.2: `esp_http_client_get_url()` returns the
  redirect target without its query, and the query of GitHub's download link is the signature. The
  download host answers `618 jwt:jwt-not-provided`, unless its cache node already holds the file;
  then it serves it without a signature (checked with 14 files: 618 before, 200 after one signed
  request). So updates only worked after somebody nearby had loaded the file. Now the query is taken
  from the Location header. Workaround for `v0.0.1` to `v0.0.3`: load `manifest.json` and the app image
  of the release in a browser, then start the update. Checked on an IPSTube with manifests of other
  projects that no cache held (the clock refuses their content): `v0.0.3` got 618 for 2 of 2, the
  fix loaded 5 of 5. A whole image followed with `v0.0.4`.
- 2027-01-01 – P5.5 release `v0.0.3` – Progress and failure reason of an update in Home Assistant,
  retries. 59 files, all jobs green. Installed from Home Assistant on an IPSTube: progress from 0 %
  to "Up-to-date" (after the image had been loaded in a browser, see above).
- 2027-01-01 – P5.2, P6.2 online update: expired GitHub links, no feedback in Home Assistant – "Update"
  in Home Assistant seemed to do nothing on a clock with `v0.0.1`. The command arrived, but the
  download ended with `HTTP 618` ("jwt:expired"), twice within a minute; another clock got it on
  four checks in a row. GitHub redirects release downloads to a link that is valid for 5 minutes and
  serves that redirect from a cache (measured: the same link for 2 min and more; others report over
  4 min). A query that was never used gets a new link, a `no-cache` header does not. Now every
  github.com request has such a query, and connection failures and server errors are tried three
  times. Home Assistant now gets the progress and the reason of a failure. Clocks with `v0.0.1` or
  `v0.0.2` still have the old code: try again after some minutes; the automatic install at night
  tries every 5 minutes. (The cause was another one, see the entry above.)
- 2027-01-01 – P5.5, P5.11 release `v0.0.2` – Same firmware code as `v0.0.1`; it brings backup, restore
  and the notes per clock to the public web installer. 59 files, all jobs green; the page on GitHub
  Pages is the tagged state, and the IPSTube Gen1 files there match the checksums of the release. A
  clock with `v0.0.1` found the release by itself and Home Assistant offered it.
- 2027-01-01 – P5.11 backup and restore in the web installer – Wish of the owner. ESP Web Tools has
  no backup, so the page uses esptool-js 0.8.1 beside it (`flasher/flash-io.js`, `backup.js`):
  blocks of 64 KB, erased ones only recognised by checksum, 460800 baud (921600 lost bytes on a
  CH340), a broken block is read again, and the checksum of the whole flash at the end. Restoring
  checks chip and flash size first and writes only blocks that differ. Nothing is uploaded. After a
  backup the stub goes back to 115200 baud and keeps running, so the installer can go on
  without holding the button again on clocks without auto-reset. Tested with the real
  libraries against a simulated ESP32 (`flasher/fake-clock.js`, in CI) and by the owner on an IPSTube:
  backup, install and restore from the browser all worked.
  The page says what to do for clocks without auto-download (`connect` in `clocks.json`): IPSTube
  (hold the button while plugging in) and newer PunkCyber clocks (no CH340, needs a modification).
  "Install" asks first if no backup was saved on the page yet. Found in that test: the IPSTube
  needs a power cycle after the install (now said under "After the install"), and "Next" on the
  success page led back to the install menu (now closes it and shows "After the install").
- 2027-01-01 – P5.5, P5.2, P5.4 first release `v0.0.1` – Published with 59 files for all 7 variants
  after the fix below; the tag was set again on the fixed `main`, as the workflow runs from the
  tagged commit and nothing had been published yet. The web installer is online at
  <https://martinius79.github.io/EleksTubeHAX2/>; an installation with it is still to be tested.
  Online update from a real release tested on an IPSTube Gen1 (`esp32-8MB-dio`): it ran a
  development build, found `v0.0.1`, loaded it from GitHub and restarted ~40 s after the check;
  the image was confirmed, clock face and broker address were kept, no core dump. As designed (D-027)
  the development build was only replaced on request; with the release running, `upd.mode` 2
  may install by itself. Open: an automatic install at night, possible with the next release.
- 2027-01-01 – P5.5 first release run failed – The tag `v0.0.1` built every variant, but the job
  "Release files" stopped: it did not install `tools/requirements.txt`, which
  `tools/release_assets.py` needs (`littlefs`, NVS generator). Fixed in `release.yml`. GitHub Pages
  is enabled now, and tags `v*` may deploy to the `github-pages` environment.
- 2027-01-01 – P6.1 broker address without a protocol – The owner entered the broker without
  `mqtt://` and got "bad broker URL". The clock now puts `mqtt://` in front when it connects
  (`mqtts://` with port 8883) and drops spaces around the address, so web UI, API, console and
  stored settings all profit; the setting itself is not changed. The web UI has a hint that the
  add-on name `core-mosquitto` only works inside Home Assistant. Host tests added.
- 2026-12-30 – P8.3 done, P8.16 added – The owner uploaded the brick digits with an own `blank.png`
  (dark blue) to the MarvelTubes Mini; the picture is used as it is. With some colour values the
  detection still goes wrong, so testing with many image sets is a task of its own (P8.16).
- 2026-12-30 – P4.7 "Clear" for the picked images – Wish of the owner while testing image sets: a
  button beside the file picker forgets the picked images, the made signs and the name. Faces on
  the clock are not touched. Tried in Edge at 390 px width; the file picker now shrinks, so a long
  file name does not push the button out of the card.
- 2026-12-30 – P8.3 no glow around the signs of digits without one – The owner confirmed the empty
  blank tube with the brick digits. The signs still had a dark red edge: dark bricks counted as a
  glow. `web/src/signs.ts` now looks at the contrast right behind the edge of the digits (generated
  faces without a glow 0.99, bricks 0.56, faces with a glow up to 0.10). Digits without a glow
  get signs without one, in their most frequent bright colour. Faces with a glow are unchanged.
- 2026-12-30 – P8.3 no rests of the digits in the made blank tube – The owner uploaded an own
  image set without signs (digits of coloured bricks on black). The signs are fine, but the blank
  tube, and with it every sign, kept a few bricks: at spots all ten digits cover, the darkest
  pixel is still a brick. `web/src/signs.ts` now clears such rests if the blank tube is a plain
  background (90 % in one colour; the rests of the bricks were 3.4 %). Generated faces with unlit
  segments, a mesh or a wide glow have 20 % or more and stay as they are; a part that touches no
  digit, such as a logo, stays as well. Faces made before need a new upload.
- 2026-12-30 – P8.4 no dots in the date – The owner checked AM / PM, `_00:00` and the alternating
  date on the MarvelTubes Mini (the other two orders were shown, not confirmed yet). As "29 12 26"
  reads like a time, dots were tried on the clock: in a tube of their own (`29.12.`, c7ee954) and
  at the lower right of the second and the fourth digit in several sizes and heights (40c7488,
  f418559, dd0c47b). The owner likes none of them, so all of it is removed again; the date stays
  as six digits. The dot was made in the firmware from the colon of the face, without space in the
  face files (`face_dot.c` in dd0c47b), should it be needed for something else.
- 2026-12-29 – P8.3 AM / PM in the look of the face – The owner likes the new colons on the
  MarvelTubes Mini (9672969, all eight stored faces replaced). AM and PM are made the same way now:
  a glyph in every generated face, and from the digits in the web UI. If an uploaded face does not
  fit, the web UI leaves out the AM / PM it made. The default faces of the 4 MB and 8 MB
  layouts at 135x240 come without them for the same reason; there the firmware draws plain letters
  until a face is uploaded again. The full default
  set at 80x160 takes 665 KB, just below the limit of 672 KB for that layout. Tested on the
  generated faces only; own images are on the list of P8.3.
- 2026-12-29 – P8.3 colon in the look of the face – First look on a clock (MarvelTubes Mini, OTA
  2d1d75c -> 0b5ffaf): order and empty tube are right, but the drawn colon looks foreign (flat, one
  colour, no glow) and blinks unevenly. Now every generated face has its own colon glyph with the
  light model of its style (one glyph more, about 10 % per file at most), and the web UI makes a
  missing colon from the uploaded digits (`web/src/signs.ts`): it measures the colour from the
  middle of a stroke over its edge into the glow and gives two dots the same course; a missing
  blank tube is estimated from the darkest pixels of all digits. The drawn colon stays for older
  files, so faces already on a clock need a new upload. Blinking: the UI task polled every 50 ms,
  so a second showed up to 50 ms late by a changing amount; it now wakes at the start of the
  second, and the colon is drawn before new digits. `face bench` also prints the times of colon
  and blank. AM / PM are still drawn by the firmware. The default faces of the 4 MB layout at
  135x240 now leave just under 192 KB for own uploads (228 KB before); the storage test asks for
  184 KB instead of 192 KB. Open: check on the clock.
- 2026-12-19 – P5.8 first four days, WiFi buffers of the ESP32 – 12 clocks recorded from 2026-12-14
  on: no crash, flat heap apart from two findings. (1) All lost 4.2 KB when the router was gone for
  3 minutes. Not a growing leak: the setup network keeps its netif and DNS task for the next time;
  opening and closing it twice on the PunkCyber cost nothing more. (2) The BeFunS HG6 lost most of
  its larger packets for hours at -45 dBm (1400 B pings: 0 of 12, other clocks next to it all), its
  free heap fell to 7.2 KB and the web UI did not load, while the time stayed right. Moving it did
  not help, a power cycle did at once; cause open. If it comes back, restart it over the API first
  to see whether that is enough. The ESP32 images now allow 16 + 16 WiFi buffers instead of 32 + 32.
  On the PunkCyber (good link) a038113 is as fast as 2d1d75c without a failed request, but the lowest
  heap under load is the same (69.0 KB, 71.1 before): the benefit on a bad link is not shown yet.
- 2026-12-14 – P8.3 four digits with a colon – New settings `clock.digits` (with seconds, HH:MM on
  the left, HH:MM on the right), `clock.blink` (on: one second on, one off) and `clock.ampm` (on:
  AM / PM on the spare tube in 12-hour format), also in the menu (Time), the web UI and Home
  Assistant. No face has glyphs for these signs, so the firmware draws them over the blank glyph in
  the colour of the digits, taken from the pixels of the "8" that differ most from the background;
  this covers uploaded faces too, and a glyph in the face goes first. Checked by numbers on all 21
  presets. The colon does not trigger the digit flash effect. Not yet seen on a clock. The date
  (P8.4) still uses all six tubes.
- 2026-12-14 – P7.10 IPSTube H401 Gen3 – A factory-new H401 with ESP32-S3 (QFN56 rev v0.2, 8 MB)
  went from the vendor firmware straight to 3824c6e over USB, after a full backup. Same profile as
  the H402: 6 panels at 40 MHz, 6 LEDs on GPIO42, faces mounted, NTP, MQTT connected, no crash;
  187 KB heap free, lowest 161 KB. The owner's visual check is fine; no LED stripe.
- 2026-12-14 – P8.4 date on the tubes – New settings `date.mode` (off, alternating, only the date),
  `date.format` (day month year, month day year, year month day), `date.every` and `date.secs`, also
  in the menu (Time > Date), the web UI and Home Assistant. Off by default. Alternating shows the
  date in the middle of each period, with the defaults from second 30 to 34 of every minute, so the
  change of the minute stays visible. Not yet seen on a clock. Open: the variant with small digits,
  which the face renderer cannot draw yet.
- 2026-12-14 – P7.9, Phase 7 owner's check – MarvelTubes Mini #1 and the third IPSTube H401 (without
  stripe), both moved from v1 today, look right. The long-run recorder watches only one of the old
  IPSTubes now: their unshielded ESP32 disturbs radio nearby.
- 2026-12-14 – P7.6 heap drop of the Xunfeng – Cause of the 508 bytes the recorder found: the WiFi
  driver allocates up to 32 packet buffers of 1.6 KB on demand, 51 KB of 58 KB free. Three bursts of
  50 UDP packets left 628 bytes on 2d1d75c, 200 packets 452; API requests, also seven at once, do
  not matter. Both S2 images now allow 10 buffers for receiving and 16 for sending. Discovery goes
  out with QoS 0: with QoS 1 the client kept a copy of all 22 messages (about 24 KB at every
  connection). Measured on the Xunfeng with 2c029fe: lowest 30.7 KB after the start (24.5 before),
  15.7 KB after the same bursts and 68 more over two minute changes, no failed request. The same on
  the MarvelTubes: 6.0 KB left after the bursts before, 18.2 KB now (17.6 KB after 69 more).
- 2026-12-14 – P5.8 recorder on Home Assistant – `tools/longrun_addon`, a local add-on for the
  always-on Home Assistant host: samples many clocks every 5 minutes with `longrun.py`, saves the
  log after every reset and new core dumps, and shows state, resets, heap curve and WiFi on one
  page. Running since today on a Pi 5 with 17 clocks on 2d1d75c (4 of them switched off).
  `longrun.py` missed a reset when the new uptime was already higher than the last one (likely at
  longer intervals); it compares with the time passed now. First finding: lowest free heap since
  the start 508 bytes on the Xunfeng and 8.2 KB on the MarvelTubes (both ESP32-S2), the others
  77 KB and more; cause open. P5.8 is done when the report has covered some days.
- 2026-12-14 – P8.15 colours as in Home Assistant – A colour picked from the defaults of Home
  Assistant's light dialog showed as "-" in the menu. Menu and colour selects now share one table
  (`bl_colors.h`) with exactly those eight values (new: Light orange, Warm white, Pink); Yellow,
  Green and Cyan stay, Home Assistant has none. A value outside a list shows as "Custom" in the
  menu. Defaults of `led.color` / `led.color2` (and `led2.*`) follow to the new Orange and Red.
  Home Assistant's conversion to hue / saturation and back returns all eight unchanged
  (calculated). Saved old values, e.g. 0xFF0000, show as "Custom" until a colour is picked again.
- 2026-12-13 – P5.8 web server blocked by a broken upload – e0c93db went to 14 of 15 clocks. On the
  NovelLife SE the WiFi broke down during the upload; clock and MQTT went on, but the web server
  reset every new connection. Its log after a restart from Home Assistant: the upload stopped after
  447840 bytes and the receive loop retried its 5 s timeout without end, in the only task of the
  server. All three receive loops now give up after 30 s without data. First guess was a lack of
  sockets: that gives the same picture (shown on the DEsign with 7 idle connections, `error in accept
  (23)`), so 16 instead of 10 lwIP sockets and TCP keep-alive (about 60 s) stay. Also seen: the
  DEsign reported a RIGHT click 3 s after an upload started (touched by someone or triggered by the
  flash writes: open).
  Checked on the NovelLife SE with f0b1a33: an upload stalled after 100 KB is dropped and other
  requests are answered after 31.6 s; with 9 idle connections every request still works.
- 2026-12-13 – P7.4, P7.6 PWM trial finished, D-039; P1.8 done – Owner's check: NovelLife SE is dark
  below 98 %, one panel flickers at 98 %; Xunfeng flickers at 99 % and is dark below. Every board
  with a switch has been tried now, only the DEsign dims that way. `disp.trypwm`, `dim.no_pwm` and
  `display.trypwm_setting` are removed. P1.8: no separate face sets, the new software dimming is
  accepted. Not yet on the clocks.
- 2026-12-13 – P7.3, P7.5, P7.7, P3.8, P1.8 owner's check – PunkCyber: the PWM trial ends like on the
  original EleksTube (nearly a copy of it), so `dim.no_pwm` is set and software dimming stays. The
  three steps of the power button work on PunkCyber, DEsign and MarvelTubes Gen1, the menu on
  PunkCyber and MarvelTubes Gen1. Software dimming (D-035) looks much better than before;
  `varisymbol` is not ideal, but acceptable. PWM not tried: NovelLife SE, Xunfeng.
- 2026-12-13 – P7.5 DEsign dims in hardware – Owner's check of the PWM trial: works perfectly. The
  enable pin only switches the panels' LEDA, so the profile is `BOARD_DIM_PWM` now (20 kHz, active
  low) and `disp.trypwm` has no meaning there any more. Still dimmed in software: EleksTube, Gen2
  (both tried), PunkCyber, NovelLife SE, Xunfeng (not tried), BeFunS and IPSTube without Q1 (no
  dimming part).
- 2026-12-13 – P7.1 PWM trial on the original EleksTube – Hard flicker between 90 and 100 %, dark
  below: the pin switches the supply of the panel controllers, which restart all the time. Software
  dimming stays; the PunkCyber has the same circuit. `disp.trypwm` is ignored and hidden on both
  EleksTubes now (`dim.no_pwm`). The device with the night mode is gone from
  Home Assistant, as wanted. The clock settings there now start with "Clock".
- 2026-12-13 – P6.2 night mode back on the clock, D-038; P7.2 PWM trial – Owner's check on the
  EleksTube Gen2: the night mode device appeared in Home Assistant and the old entries went away,
  but one more device per clock is not wanted. The PWM trial (`disp.trypwm`) has no effect there:
  the panel backlight stays on whatever the enable pin does, so software dimming stays and "off"
  is a black image. Next boards to try: EleksTube (original), DEsign.
- 2026-12-13 – P6.2, P8.15 menu and Home Assistant compared, D-037 – Asked for by the owner: night
  mode as a device of its own, backlight effect at night (`night.mode`), colour 2 in Home Assistant,
  `format_24h` instead of the inverted 12-hour switch, no LED count, hardware dimming only on the
  IPSTube Gen1, the same names in menu, web UI and Home Assistant ("Backlight", "From", "Until",
  "Reverse direction"). Host tests only so far.
- 2026-12-13 – P8.15 one speed for all effects – `led.pulse`, `led.breath` and `led.rainbow` removed
  (asked for by the owner): `led.speed` already scaled them. At 100 % they run as their defaults did
  (30 and 12 per minute, 8 s). The clock empties the discovery topics of the three Home Assistant
  entities. The entry is called "Effect speed" in the menu and the web UI, as in Home Assistant.
- 2026-12-13 – P3.8 power button in three steps, D-036; PWM trial for switch-only boards – Asked for
  by the owner. The boards that dim in software are the same as in v1 (EleksTube, Gen2, PunkCyber,
  NovelLife SE, Xunfeng, DEsign, BeFunS, IPSTube without Q1). On the EleksTube family and the
  Xunfeng the MOSFET switches the ground of the whole panels, on the NovelLife SE VCC and LEDA: PWM
  there also cuts the controller's supply, which is why v1 never dimmed with it. The IPSTube's Q1
  works that way too (per v1's notes) and dims well, and on the DEsign the pin only drives LEDA. So
  it may work: the advanced setting `disp.trypwm` (off) puts the 20 kHz PWM on the switch. To be
  tried per board; where it works, the profile becomes `BOARD_DIM_PWM` and the setting goes away.
  Found on the way: v2 did not initialise the panels again after switching them off. Host tests
  only so far, nothing checked on a clock.
- 2026-12-13 – P7.4, P7.5, P7.8 owner's check of the input – NovelLife SE (gesture sensor), DEsign
  (touch sensor) and MarvelTubes Gen2 (buttons): press, hold and the menus work. Build 3cf63ca
  installed over OTA on all 15 clocks, all confirmed, settings kept. Open: owner's check of the
  software dimming at night and of the input on the remaining clocks.
- 2026-12-12 – P1.8 software dimming, D-035 – User report: the faces look terrible on clocks with
  software dimming once night mode starts. Cause: levels scaled the pixel values linearly, so 20 %
  gave 3 % of the light in 6 coarse steps. Now the level means light (gamma 2.2) and the steps are
  dithered. The displays are brighter at night than before at the same setting. If this looks
  good on the panels, separate face sets (P1.8) are not needed.
- 2026-12-12 – P8.15 wrong colours on the stripe – With the seconds effect, stripe LEDs stayed white
  or blue instead of red, always behind LED 21: 512 symbols of RMT memory hold 21.3 LEDs, and the
  refill interrupt waits while the flash is read for the new digit. Chains that do not fit into
  RMT memory are now sent by DMA over SPI3 (ESP32, S2, S3); up to 6 LEDs still use RMT. The
  second colour is red by default (it was a colour the menu could not name).
- 2026-12-12 – P8.15 backlight rework after the owner's check, D-034 – Tubes and stripe are
  separate zones with their own effect, speed and direction. The stripe is wired from right to
  left, so every effect ran backwards there; photos show the tubes evenly above the 28 LEDs (one
  every 4.67), so the light now falls off around the middle of each tube instead of groups of 4
  or 5 LEDs. Scanner 2.5 times slower, candle slower with rare draughts instead of constant
  flicker. Colours are rounded instead of cut off (dim orange turned
  red). Fixed: the hour chime never showed over rainbow and candle. The digit flash shows itself
  in the on-device menu. New: colour wave, duo scanner; daylight removed. Rainbows now move in
  the set direction (left to right by default, before: right to left).
- 2026-12-12 – third IPSTube Gen1 (H401 with the 34-LED stripe, hardware dimming) – Moved from v1
  over USB, build dd931bf: 6 panels at SPI 40 MHz, NTP, MQTT connected 6.7 s after the start, v1
  topics cleared, `led.count` 34. First clock with the one-at-a-time image check and the shorter
  WiFi log: no `bootloader_mmap` error. The backlight driver no longer asks for more RMT memory
  than the chip has (five failed attempts in the log with 34 LEDs). Visual check of the stripe
  open. For clocks without auto-download circuit: one esptool session for everything, the stub
  keeps its baud rate and a second call cannot connect.
- 2026-12-12 – all 14 clocks on f130ad7 – Over OTA, one after the other: each confirmed, settings
  and face unchanged, NTP and MQTT up. Start of the observation period for heap and log. Once on the
  PunkCyber: `esp_image: bootloader_mmap failed` 7 s after the start, without effect; probably two
  checks of the other firmware slot at the same time (`GET /api/ota`). Follow-up: look at it.
- 2026-12-12 – P7.7 MarvelTubes on 94077a4 – Same load test as on the Xunfeng without a failed
  request or draw: internal heap 76 KB free (53 before), lowest 17 KB (8 after 2.2 h), largest block
  35 KB (32); MQTT connected 7 s after the start.
- 2026-12-12 – Phase 7 – The owner confirmed that all clocks show the correct time. The rest of the
  visual checklist (colours, LED order, buttons, dimming) is still open per clock.
- 2026-12-12 – P7.6 heap peaks of the Xunfeng – Measured with heap hooks in a temporary image. Two
  causes: `GET /api/config/schema` built all 49 entries in RAM (500 "out of memory" on the Xunfeng,
  so the settings page did not load; 0.9 KB left), and drawing a digit needs 24 KB at once (15 KB
  decoder, 2 x 4.3 KB rows). The schema is now sent entry by entry, and the S2 images keep the WiFi
  library code in flash. Same load (two browsers, also at the minute change), build 94077a4: free
  60 KB (37 before), lowest 26 KB, largest block 49 KB (28), no failed request or draw. Built for
  the MarvelTubes too, not yet installed there.
- 2026-12-12 – P6.1 MQTT waits for WiFi – The first attempt always failed and the client then paused
  10 s. Xunfeng: connected 6.6 s after the start, without the error lines (other clocks: 16 s).
- 2026-12-12 – P7.10 IPSTube S3 updated – Build e2ab451 with the USB interrupt fix over OTA:
  confirmed, displays, WiFi and MQTT up, no crash. The crash loop itself was not provoked there.
- 2026-12-12 – P7.6 Xunfeng has no PSRAM – A test image with the PSRAM support of D-032 found none
  at start (standard pins, CS on GPIO26). The module is an ESP32-S2-WROOM-I (photo by the owner):
  the WROOM has flash only, PSRAM comes with the WROVER. The clock then got the normal image again. So its peaks
  (lowest internal heap 1.3 KB after 15 h) have to be reduced in the firmware. Follow-up: find
  what runs at the same time as the 16 KB decoder buffer.
- 2026-12-12 – P5.10 done, PSRAM on hardware – Build e830014 over OTA on MarvelTubes Mini,
  MarvelTubes and BeFunS HG6, all confirmed. A deliberate panic on the Mini: `GET /api/log` then
  showed the lines before it, the start marker `CRASH (panic)` and the new start. MarvelTubes: 2 MB
  PSRAM found, internal heap shortly after the start 53 KB free (37 KB before, there after 15 h),
  largest block 31 KB (15 KB); lowest value 10 KB after 93 s, to be compared after some days.
  Syslog not tested (no server). The WiFi driver fills about half of the ring at every start.
  Open: PSRAM of the Xunfeng.
- 2026-12-12 – P5.10 remote log (new), PSRAM on the MarvelTubes – Asked for by the owner after a
  crash loop that could only be seen on the serial port. Component `logbuf`: 6 KB ring in RTC
  memory, `GET /api/log`, log card on the status page, `log.syslog` (D-033); host tests for ring,
  target and message format. The MQTT log line no longer shows `user:password@` of a broker URL.
  Heap values in the API, console and menu now count internal RAM only, PSRAM is listed apart.
  Reason for the PSRAM (D-032): both S2 clocks have about 37 KB free, but the lowest values after
  15 h were 1.3 KB (Xunfeng) and 1.1 KB (MarvelTubes); no leak, short peaks. Built, not yet run on
  a clock. Open: does the Xunfeng have PSRAM, and what causes its peaks.
- 2026-12-12 – fix (P7.9, P7.10): crash loop on clocks with a USB-Serial-JTAG console – A
  MarvelTubes Mini froze, went black and restarted about every 7 s, also in safe mode. Root cause:
  the ROM loader leaves the bus reset interrupt (`USB_SERIAL_JTAG_INT_ENA` bit 9) enabled after
  flashing over USB, and a CPU-only reset keeps it. The IDF console driver never acknowledges it, so
  one USB bus reset locks the CPU in the interrupt handler until the task watchdog fires, again
  after every restart. `cli_start()` now clears all enables before the driver is installed. Checked
  on the Mini with the stale state set through JTAG: old firmware loops, new one boots and connects.
  What reset the bus on the desk (PC standby, hub) is not proven. A power cycle clears the state;
  the same code serves the IPSTube S3 (built, not tested there). Follow-up: flash with
  `--after watchdog-reset` on such clocks.
- 2026-12-12 – fix (net): no new attempt after a refused `esp_wifi_connect()` – No event follows a
  refused call, so the clock could stay offline until a restart; it now tries again after 15 s.
  Found by reading the code while a BeFunS HG6 stayed offline (setup network, hint on the tubes)
  after an outage that the other clocks got over; not proven to be what happened there.

- 2026-12-12 – P8.15 backlight effects – Eight new `led.mode` values (5-12) and the hour chime (`led.chime`, off by default), chosen by the owner from a list of ideas; `led.color2` for the gradient. Effects stay pure functions of time and settings (host tests for each: range, movement, tube mapping, digit flash fading, daylight colours, chime only at the full hour); the driver adds the local time (ms after midnight, -1 before the clock has a time) and the digit changes reported by the clock view. Per-tube effects map LEDs to tubes (6 LEDs, or the IPSTube's 6 + 28 stripe). Menu: new effects, Colour 2 and Hour chime; web UI and Home Assistant (effect list, `led_chime` switch) too. Notification flashing from Home Assistant went into P8.6. To check on the clocks: digit flash on the right tube each second, direction of seconds / scanner on boards with reversed digits.
- 2026-12-12 – P6.2 follow-up: more Home Assistant entities – Asked for by the owner: night mode from / until (text `HH:MM`) and night levels (percent), the v1 backlight speeds as settings (`led.pulse` and `led.breath` per minute, `led.rainbow` in ms; before they were fixed at 30, 12 and 8 s, now also in the web UI), LED count, hardware dimming (only on boards that dim in hardware; elsewhere the discovery topic is emptied), time zone, a restart button, a firmware update entity (installed / newest installable release, `install` runs the P5.2 update) and the diagnostics IP and free face space. 22 entities instead of 8, driven by one table; entity names never reuse a v1 name, so the v1 clean-up (D-031) cannot remove them (checked by a test). Defaults changed on request: night mode on (22:00-07:00, 20 % / 10 %), leading zero on. 139 host tests. Follow-ups: the speeds are not in the on-device menu yet; with `upd.mode` 0 the clock never checks, so Home Assistant shows no update until one is checked in the web UI.
- 2026-12-12 – P7.10 IPSTube S3 on hardware – An IPSTube H402 with ESP32-S3 (QFN56 rev v0.2, 8 MB flash, no PSRAM used) moved from v1 over USB. IPSTube clocks have no auto-download circuit: download mode by hand, esptool with `--before no-reset --after no-reset`, then a power cycle. The variant still had the UART0 console, so the native USB port only mirrored the log and took no input; `esp32s3-8MB` now uses the USB Serial/JTAG console like the C3. Profile as derived from v1: 6 panels 135x240 at 40 MHz (mode 3), 6 LEDs on GPIO42, boot clean (no warnings), NTP time, faces mounted (1244 of 1920 KB), OTA update confirmed. Marked supported in the installer; the owner's visual check (digits, dimming, LEDs, button) is still open.
- 2026-12-11 – fix (P6.2, D-031) – Home Assistant still showed v1 entities on the BeFunS ("Main", "Back", "Blank Zero Hours" twice): v1 had used the node ids `befuns-96e080` and `f-v2024-96e080` there, the v2 id is `befuns-hg6-96e080`, and HA merges devices by MAC. The broker also still held `marveltubes_mini-54e438` (v2: `marveltubes-mini-54e438`). The clock now subscribes to the v1 topic patterns and empties every retained v1 topic whose node id ends in its own MAC suffix. Second clock (IPSTube S3): v1 had also published seven later entities (`tz_auto`, `night_start`, ...) and cut long topics to 63 characters (`.../rainbow_duration/confi`); both are matched now (subscription filters end in `#`). 136 host tests.
- 2026-12-11 – P7.11 BeFunS HG6 (new) – Profile from the v1 measurements (`docs/Hardware BeFunS
  HG6` in v1): ST7735 80x160 red tab as on the DEsign (BGR: TFT_eSPI's REDTAB160x80 default),
  direct CS lines, hard-wired backlight (software dimming only), three buttons (no power
  button), XL1307 = DS1307 clone (new RTC type; the clock-halt bit means "not set"), buzzer.
  Shares the image variant `esp32-8MB-dio` with the IPSTube Gen1 (both DIO 40 MHz); the
  variant now enables the Boya flash driver (the generic one warned at every boot). Migrated
  from v1 over USB after a full flash backup (kept locally): DS1307 found with a valid time, 6
  panels at SPI 20 MHz, 6 LEDs, nixie-glow and the 80x160 default faces (580 KB of 1.9 MB). The
  IPSTube H402 got the current build and `varisymbol` over the API. Visual check open (also the
  LED order: the chain starts at the leftmost tube).

- 2026-12-11 – P7.8 MarvelTubes Gen2 on hardware, all clocks updated – Migrated from v1 over
  USB: build default profile, 6 panels at SPI 20 MHz, NTP time (no RTC), no errors in the boot
  log; now "supported" in the installer (visual check still open). The other migrated clocks
  got the current build over the API (OTA), an emptied storage with the default faces in their
  own panel size and `clock.face` = `nixie-glow`.

- 2026-12-11 – P4.8 default faces per panel size – Chosen by the user: `varisymbol` joins the
  default faces and `nixie-glow` becomes the default `clock.face` (a clock without the file
  shows the embedded `minimal`, as before). The storage images now carry only one panel size
  (`storage-<flash>-<panel>.bin`, `storage_image.py --size`); the clock's board manifest takes
  the one that fits its panel (`panel` in `flasher/clocks.json`). The full set goes in when it
  fills at most 75 % of the partition, else the small one. Used / free: 4 MB 135x240 small set
  700 / 196 KB, 4 MB 80x160 full set 580 / 316 KB, 8 MB 1244 / 676 KB, 16 MB 1244 KB / 6.7 MB.
  Varisymbol alone: 168 KB at 135x240, 81 KB at 80x160.

- 2026-12-11 – Phase 7 boards (P7.1–P7.10) and P5.4c, awaiting the owner's visual check – All
  ten profiles are in `components/board` (pins from v1). New parts: `i2cbus` component (shared
  `i2c_master` buses), 74HC595 CS backend (bit-banged, optional OE/MR pins), I2C-expander CS
  backend with expander dimming (MarvelTubes Mini), ST7735 init (80×160, BGR), DS3231 and
  RX8025T over I2C (oscillator-stop / voltage-low flags mean "not set"), ESP32 touch pads
  (DEsign: hold right = MODE hold, hold left = POWER) and APDS-9960 swipes (up/down =
  left/right, left = POWER, right = MODE), buzzer held low at boot, PICO-D4 pin rules
  (EleksTube Gen2). Variant defaults: esp32s2-4MB xunfeng, esp32s2-16MB marveltubes,
  esp32-16MB marveltubes_gen2, esp32s3-8MB ipstube_s3, esp32c3-4MB marveltubes_mini (console on
  USB-Serial-JTAG); esp32-4MB serves five clocks and has no default, so the web installer now
  writes an NVS image with `board/profile` per clock (`webflasher-board-<id>.json`,
  `nvs-<id>.bin` after the factory image; `esp-idf-nvs-partition-gen` 0.4.0). Host tests
  133/133. Migrated over USB from v1 and booted without errors: EleksTube (DS3231 found),
  EleksTube Gen2 ×2 (PICO-D4, QIO 80 MHz works), PunkCyber ×2, NovelLife SE (RX8025T found,
  APDS-9960 ID 0xa8), DEsign (ST7735 at 27 MHz, DS3231 found, OTA over the API worked, touch
  baselines about 900 / 700), Xunfeng (DS3231 found), MarvelTubes (RX8025T found, SPI 20 MHz),
  MarvelTubes Mini (expander ready, SPI 10 MHz). Not connected: MarvelTubes Gen2 (P7.8, see
  the later entry) and IPSTube S3 (P7.10) - built, not run; "not supported" in
  `flasher/clocks.json` until tested. Checklist for the visual check per clock (tick P7.x after it): picture right side up,
  colours right (BGR), no offset or garbage lines on the ST7735 clocks; digit order left to
  right (PunkCyber, Xunfeng reversed); all buttons / touch pads / swipes; display dimming (PWM,
  switch or expander) and night mode; backlight LEDs in digit order; buzzer silent; time kept
  over a power cycle without WiFi on the RTC clocks. P5.4c still needs one real install from
  the Pages site. Follow-ups: esp32c3-4MB has only 9 % of its app slot free; the menu hints say
  "MODE" also on the touch clock; v1 also knows a BeFunS HG6 clock (not planned yet).

- 2026-12-11 – follow-ups from the Phase 6 test – New setting `led.count` (0: board value,
  up to 64; applies after a restart) for the IPSTube with the 34-LED stripe. 34 LEDs need 816
  RMT symbols, more than the ESP32 has for one channel: the backlight now takes the largest RMT
  memory it can get and only then the default, so a long stripe gets fewer and less urgent
  refills (to be checked on the stripe clock for flicker). Clocks without the Q1 transistor:
  `disp.hwdim` is now a normal setting in the web UI with a hint, `GET /api/status` reports
  `display.hwdim` (board can dim by PWM), and the on-device menu has Display > Hardware
  dimming. Deleting the embedded `minimal` answers 400 instead of 404. Build surprise: the VS
  Code ESP-IDF extension added new `.c` files to the `CMakeLists.txt` files of the freshly
  extracted `managed_components/espressif__mqtt`, and the component manager refused it as
  corrupted - restored from its cache.

- 2026-12-10 – Phase 6 done (P6.1–P6.4), P4.8 default faces – Checked in Home Assistant by the
  user: 8 entities on the device, lights, select and switches work, no `object_id` warning in
  the log. The test clock has no Q1 transistor: display dimming from HA showed no effect until
  `disp.hwdim` was switched off (software dimming; "off" draws black, the panel backlight
  stays on) - such clocks need that setting; a hint in the web UI / menu would help (follow-up).
  New: the discovery is sent again when the face list changes (upload / delete), otherwise HA
  kept offering deleted faces. Default storage content chosen by the user: nixie-glow, in14,
  nixie-mesh, neon-outline, vfd, seg7-block-red, seg7-block-bw in both panel sizes (~1.5 MB,
  8 MB and 16 MB layouts); the 4 MB layouts (896 KB) get nixie-glow, neon-outline, vfd and the
  two seg7-block faces (~730 KB) so own uploads still fit; `minimal` is embedded (D-021).
  Earlier the IPSTube had been flashed with all 19 generated faces by mistake; reduced via the
  API to the default set plus the face in use.

- 2026-12-09 – P6.1–P6.4 broker test, D-029 – Second IPSTube H401 (with the 34-LED stripe; v2
  lights the first 6) moved from v1 to v2 over USB without a full erase: bootloader, partition
  table, otadata, app and a storage image with 19 faces written, NVS and coredump regions erased
  first so no v1 data is read as v2 settings. Setup network joined with a phone and the home
  WiFi entered through the captive portal (the open point of P4.2). MQTT against the home
  broker (Mosquitto, plain 1883): connects within a second, 8 discovery messages and the
  retained state arrive; every command works through the real patch path (face, display
  on/off restoring the brightness, backlight colour / brightness / effect / off, the three
  switches); `banana` and brightness 999 handled (refused / clamped). Found and fixed: every
  command gave **two identical state messages** 0.3 s apart (the command woke the task at once
  and the settings listener's batch timer fired again) - commands now use the same delay; an
  **unknown face was accepted** (`clock.face` stored "does-not-exist", HA would show an option
  that does not exist) - `api_config_patch()` now refuses unknown faces for REST and MQTT
  (`api_set_face_check`). User decisions: topic base `elekstubehax2`, clock names as in v1
  (host `ipstube-cd1f64`, HA device "IPSTube Tube Clock (CD1F64)", manufacturer IPSTube) - D-029;
  verified on the clock after an OTA update. Still to check in Home Assistant itself: entities
  shown and usable, and whether HA warns about `object_id` (deprecated in favour of
  `default_entity_id`). Follow-up: LED count of the stripe as a runtime option.
  Home Assistant check by the user: device "IPSTube Tube Clock (CD1F64)" appeared, but with 15
  entities - the 7 of v1 hung on the same device id; their retained discovery topics were
  cleared by hand, and v2 now clears the v1 topics of its own id when it connects (D-029).
  Dimming and on/off of display and LEDs from HA showed no effect: night mode was on and it was
  night, so the clock used `night.bright` / `night.led` while MQTT changed the day levels. The
  lights now show and set the levels of the current period, like the on-device menu, and the
  state is resent when the period changes (verified at night: state 51 / 26, a dim command sets
  `night.bright`). 127 host tests.

- 2026-12-05 – fix (backlight, P3) – Some WS2812 backlight LEDs flickered every few seconds
  (reported by the user, always at least four, i.e. the later LEDs). The frame (6 × 24 RMT
  symbols) did not fit the 64-symbol RMT block, so the refill interrupt came late now and then
  under WiFi load and corrupted the rest of the transmission, 40 times a second. Now the RMT
  channel gets memory for the whole frame (192 symbols on the ESP32, fallback to the default
  where a chip has too little) and the frame is only sent when it changes.
- 2026-12-04 – P6.1–P6.4 implemented, not ticked yet – `components/mqtt_ha` (D-028,
  `docs/MQTT.md`): `espressif/mqtt` client, settings `mqtt.*` (off by default, web UI group,
  console `mqtt`), discovery for 2 lights (template schema), face select, 3 switches, 2
  diagnostic sensors; one retained state topic with batched updates; commands -> settings patch ->
  `api_config_patch()`. Host tests cover discovery, state and every command through the real
  patch path. On the IPSTube only the client lifecycle is verified (on -> unreachable broker
  reported, off -> client gone, heap back to ~150 KB); there is no broker in this network yet.
  Ticks follow after a test with Home Assistant. App +33 KB; `esp32c3-4MB` now has only 10 %
  (148 KB) of its slot left – the 4 MB layout needs a look before Phase 7 (P7.9).
- 2026-12-04 – P5.4 done (first deployment with the first release) – Web installer in
  `flasher/` (plain HTML/JS, ESP Web Tools 10.5.2 vendored from npm, no CDN): choose the clock
  (`flasher/clocks.json`, unsupported models listed but disabled), install the factory image plus
  the storage image with the default faces. `tools/flasher_site.py` builds the site from the
  release files and copies the images next to the manifests (release downloads have no CORS
  headers); `release.yml` publishes it to GitHub Pages on releases that are no pre-release – the
  repository needs Settings > Pages > Source "GitHub Actions" once. Local dry run: one variant =
  34 files, 3.9 MB. Improv (P5.4b) and per-clock board profiles (P5.4c) split off. Found on the
  way: the P5.7 core dump summary used the Xtensa backtrace fields, so `esp32c3-4MB` did not build
  (fixed: RISC-V shows no backtrace, the dump decodes with the ELF). App sizes: 4 MB variants have
  12 % (C3) to 19 % (S2) of their 1.5 MB slot left – watch it.
- 2026-12-04 – P5.2 done (install from a real release still to be tested) – New component
  `update`: reads `manifest.json` of the newest release, compares `git describe` versions (tag,
  rc, commits after the tag; development builds are never replaced automatically), streams the
  app image of its variant through the `ota` component while hashing it (PSA SHA-256 against the
  manifest). REST `/api/update` (+ `/check`, `/install`), console `update`, card on the firmware
  page, settings `upd.mode` (off by default) and `upd.repo` (GitHub `owner/name` or a base URL for
  self-hosting). Surprise: `esp_http_client_set_redirection()` keeps the transport of the first
  scheme, so an http -> https redirect sent plain TCP to port 443; every redirect now gets a new
  client. Verified on the IPSTube: TLS to github.com and GitHub Pages, redirect chains (301 + 302,
  http -> https), 404 without a release; free heap during the TLS check drops to ~84 KB. Not yet
  run on hardware: download + install, because there is no release yet (first tag, or a local
  test server with `upd.repo` pointing at it). App image now 1.29 MB.
- 2026-12-04 – P5.8 setup done, multi-day run started – `tools/longrun.py record` polls
  `/api/status` + `/api/system` every 60 s into `samples.jsonl`, detects resets by the uptime
  drop, downloads core dumps, optionally logs the console with timestamps (`--serial`, without
  touching DTR/RTS); `report` gives availability, resets with reasons, heap trend in KB/day
  (fitted per run, so the jump at a reset does not count), lowest heap, WiFi disconnects
  (new counter `wifi.disconnects`) and RSSI. First recording on the IPSTube: heap 155 KB flat,
  0 disconnects; the run continues and is the baseline for P5.9. P5.8 is ticked once a recording
  of several days exists.
- 2026-12-04 – P5.5 done (not yet run on GitHub) – `.github/workflows/release.yml`: on a `v*`
  tag (or manually) it reuses `build.yml` (now `workflow_call`, artifacts include the ELF),
  builds the default storage image per partition table (`storage_image.py --default --trim`;
  4 MB 664 KB, 8 MB 1920 KB, 16 MB 492 KB instead of the full partition) and runs
  `tools/release_assets.py`, which writes stable asset names (`elekstubehax2-<variant>.bin`,
  `-factory.bin`, `.elf`, `storage-<size>.bin`), `manifest.json` (OTA, sha256 per variant, for
  P5.2), `webflasher-<variant>.json` (P5.4) and `SHA256SUMS`; tags with `-` become
  pre-releases. Each variant now names itself (`CONFIG_APP_VARIANT`, `main/Kconfig.projbuild`),
  reported as `variant` in `/api/system` and `/api/ota`. Dry run locally; the first tag run on
  GitHub is still to be watched.
- 2026-12-04 – P5.7 done – Core dumps (ELF, the only format in IDF 6) go to the existing 64 KB
  `coredump` partition. Verified on the IPSTube with `crash yes`: 19.6 KB written in 0.3 s;
  after the restart the log points to it, `/api/system` and the console `coredump` show reason,
  task, PC and backtrace, the status page shows it with Download / Delete.
  `GET /api/system/coredump` (raw flash format) decodes with `esp_coredump info_corefile -t raw`
  and the build's ELF to the exact line (`cli.c:451 cmd_crash`). App +17 KB, free heap after
  boot ~148 KB. Release builds must keep their ELF files (P5.5).

- 2026-12-04 – P5.3 done – Safe mode (`components/safemode`, D-026): crash counter in RTC memory
  (pure logic host-tested), cleared after 60 s of running. Verified on the IPSTube: three
  `crash yes` (new console command, also for P5.7) in a row log "crash reset 1 of 3", "2 of 3",
  then "SAFE MODE (repeated crashes)"; the web UI shows a banner on every page, the status page
  a board profile choice (`GET /api/boards`, `PUT /api/board`); `POST /api/system/reboot?safe=1`
  forces it for tests, a plain restart leaves it. Heap in safe mode 169 KB free. **Bug found and
  fixed in net:** switching to APSTA while the station was still connecting left the driver
  stuck in "connecting" forever (no event, every further connect `ESP_ERR_WIFI_CONN`); now the
  attempt is aborted and restarted after every mode change. Before the fix the clock was
  unreachable in safe mode; after it the home network connects 8.6 s after start with the
  setup network open. The same could have hit the normal setup network opening during a
  reconnect.

- 2026-12-04 – P5.6 done – Factory reset (`components/factory`, D-025): all settings to defaults,
  board profile kept, faces only on request. Mode button held from power-on: the displays count
  down 10 s ("Factory reset / keep holding / release to cancel"), button events are swallowed
  meanwhile. Also `POST /api/system/factory-reset` (`{"confirm": true}`), console
  `factory-reset yes [faces]` and a button on the status page. Installed via OTA; the console
  refuses calls without `yes`. Not run on the clock (it would erase the WiFi credentials while
  nobody is there to enter them again) - the button countdown and a real reset are to be tried
  by hand.

- 2026-12-04 – P4.7 done – Faces from images in the browser: `web/src/etf.ts` ports the Python
  encoder (corner background, uniform crop, RAW / RLE / PAL8_RLE / DEFLATE565 / DEFLATE_PAL8,
  smallest wins) plus a reader for the tests. DEFLATE comes from pako with `windowBits` 12
  (`CompressionStream` cannot limit the distance); only its deflate module is bundled - the web
  UI grows from 14 to 27 KB gzip. Node tests: every shared fixture gives the expected outcome and
  pixels, JS re-encodes of the Python fixtures decode to the same canvases, all encodings round
  trip with distances <= 4096. Re-encoding real facegen faces in JS gives identical pixels and
  nearly identical files (nixie-glow 305772 bytes in both, minimal +16 bytes), 30-115 ms per
  face. Faces page: pick images named by digit (`0.png`, `clock_7.bmp`, `colon.png`, ...),
  shrink to fit and centre on the top-left colour like `etf.py`, preview in RGB565, name,
  upload or download `.etf`. Checked on the IPSTube via Edge DevTools automation: 10 generated
  200x400 PNGs -> 14 KB DEFLATE_PAL8 face, stored and accepted by the firmware's full check; a
  JS-encoded face also drew correctly on the clock (`face bench` 17 / 104 ms). Browser scaling is
  not Pillow's LANCZOS, so images that are not already panel-sized may differ slightly from
  `etf.py --size`.

- 2026-12-04 – P4.8 done – Face storage: `GET /api/faces` reports used / total bytes and whether
  the partition is mounted; uploads that do not fit (free space minus 8 KB for LittleFS) are
  refused before any byte is written (`507 not enough space (896 KB free)` for a 1 MB file on the
  IPSTube, 1016 of 1920 KB used). Explicit format via `POST /api/storage/format`
  (`{"confirm": true}`), console `storage format yes` and a button on the faces page; it runs
  with the active face file closed (`faceview_with_files_closed`) and also mounts a partition that
  was unreadable at boot. `/storage/faces` is created on mount. `tools/storage_image.py
  --default` renders `nixie-glow` in both panel sizes into the image (fits the 896 KB partition of
  the 4 MB layout, tested). Formatting was not run on the clock (it would delete the uploaded
  faces) - to be tried by hand.

- 2026-12-04 – P4.9, P4.4 done – Time zone picker: `/api/timezones` streams the built-in list
  (tzdata 2026f, 597 zones) as chunked JSON; the settings page groups it by region and offers
  the browser's own zone with one click (no IP geolocation, D-024). `PATCH /api/config`
  refuses unknown zones (`Mars/Olympus` -> 400 "time.tz: unknown time zone", host-tested and
  checked on the IPSTube via OTA). Field grid uses `minmax(0, ...)` so long select options
  cannot widen narrow screens. Headless Edge on Windows cannot render below ~500 px width, so
  phone layouts are checked at 600 px.

- 2026-12-04 – P4.2 done – Setup network: opens without credentials or after 2 min without
  connection (`wifi.ap` never / when needed / always, optional WPA2 `wifi.appass`), named like
  the host name; the station keeps trying but pauses while phones are connected (channel scans
  disturb them). DNS responder (pure, host-tested) answers every A query with 192.168.4.1;
  page requests that arrive over the setup network for other hosts get a 302 to the WiFi page
  (captive portal). Displays show "WiFi setup / join / password / open 192.168.4.1" for 10 s
  every 30 s while it is open and the home network is not connected. Verified on the IPSTube
  (installed via OTA, 1.09 MB in 20 s): `wifi.ap` = always opens it while the home connection
  stays up, back to "when needed" closes it; heap 154 KB free with it open. Not verified: joining
  it with a phone (the PC cannot scan without location permission) - to be checked by hand.
  Improv moved to P5.4, the status icon to P8.2.

- 2026-12-04 – P4.6 done – Web UI: one self-contained page, 34 KB / 13 KB gzip, embedded in the
  app (+14 KB), served for every GET outside `/api` with an ETag (304 on reload). Pages:
  status, settings (generated from the schema, grouped, widgets for percent / colour / time /
  choices / faces, advanced toggle, one PATCH per save), faces (use, upload with progress,
  delete), WiFi (scan, change), firmware (upload with progress, waits for the restart). Checked
  on the IPSTube with headless Edge; installed via OTA (1.09 MB in 45 s, confirmed after 30 s
  with WiFi back). OTA confirmation hardened first: a new firmware is kept only when display,
  clock, API and WiFi run; otherwise it rolls back by itself after 3 min. Free heap with the
  page loaded: 153 KB (lowest 134 KB). Decision: embedded in the app instead of a separate
  partition - one OTA updates both, and 13 KB do not justify a partition.

- 2026-12-04 – P5.1 done – Firmware update over WiFi with rollback, verified on the IPSTube.
  The rollback bootloader (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, +80 bytes, 21 % headroom
  left) went on once over USB together with the app; from now on updates need no download
  mode. Upload of the 1.05 MB app: 27.7 s (~38 KB/s, flash erase/write bound), restart into
  `ota_1` as `pending`, `valid` after the 30 s confirmation. Rollback: second update into
  `ota_0`, reboot via API before the 30 s -> back on `ota_1`, `ota_0` marked invalid. Refused
  before writing anything: ESP32-S3 image ("built for another chip"), bootloader and `.etf`
  files ("not a firmware image"). Consequence for USB flashing: after an OTA the clock may run
  from `ota_1`, so a USB app flash must also write `ota_data_initial.bin` at 0xE000.
  Follow-ups: a power cut in the first 30 s after an update also rolls back (wanted);
  progress display on the clock during an update would be nice (P4.6 shows it in the browser).

- 2026-12-04 – P4.3, P4.5 done (D-023) – mDNS: the PC resolves `elekstube-d24b00.local` right
  after boot; the name follows `dev.name` at once (DHCP host name from the next connection).
  REST API checked on the IPSTube over WiFi with curl: status, system, config (GET, PATCH with
  type / range / unknown-key errors 400 / 404 and nothing applied, `null` resets), schema
  (32 settings, secrets only as `set`), faces (17 KB upload in 0.6 s, garbage rejected with
  400, delete), WiFi scan (2.4 s, 3 networks), password: 401 without / with a wrong password,
  200 with it, removed again via PATCH `null`. Heap with HTTP server and mDNS: 163 KB free,
  minimum 140 KB, largest block 110 KB. App 1.04 MB (+82 KB for cJSON, mDNS, httpd; 66 % of
  the slot free). New managed components espressif/cjson 1.7.19 and espressif/mdns 1.15.1
  (NOTICE). Small follow-up: deleting the embedded `minimal` answers 404, 400 would be clearer.

- 2026-12-04 – P4.1 done – WiFi STA on the IPSTube Gen1: credentials entered by the user on the
  console (`wifi set`), connected after ~6 s from power-up, -62 dBm, stable. Free heap with WiFi
  184 KB (minimum 159 KB, largest block 110 KB) - enough room for HTTP server and REST. Surprise:
  SNTP never synced in the first build - lwIP's `sntp_setservername()` keeps only the pointer,
  and the name lived on the stack of the event handler. Reworked: SNTP is configured in
  `timekeeping` before the first connection, servers `time.ntp` / `time.ntp2`
  (time.cloudflare.com) / `time.ntp3`, interval `time.ntp_min`, optional DHCP server
  (`time.ntp_dhcp`, slot 0), every change applies at once; `time` lists the servers with their
  reachability. First sync ~2 s after the IP address, clock then matched the PC to the second
  (it had been ~100 s behind); in that run the answer came from the second server, so the
  fallback works. Menu: no hold bar on information entries, IP address wraps at the dots.

- 2026-12-04 – Phase 3 done (P3.6–P3.8, P8.1) – Menu accepted by the user after three rounds
  (night labels "Display brightness" / "Light brightness", '%' glyph was missing and showed
  as '?', night defaults moved onto the 10 % grid: 51 / 26). Night mode checked on the clock via
  console: window around the current time -> "night: display 51, backlight 26" within a second,
  off again -> day levels. After power-up the clock runs standalone with the RTC time (source
  `rtc`) - the Phase 3 criterion. The clock was ~100 s behind the PC because the time had been
  set by hand in the menu (seconds become 00); NTP follows in P4.1. Faces on the clock reduced to
  11 by the user; `neon-blue` looked like a coloured `minimal` -> neon classic rework under P1.7.
  The user has more remarks on setting the time (to follow).

- 2026-12-03 – P3.8 second attempt (D-022) – User test of the first menu: labels and face names
  were cut to six characters (all `neon-outline-*` faces looked the same), the short labels were
  cryptic, the effect of a change was not visible, the navigation was not explained, and holding
  the button to enter an item kept running through the values. New: menu tree (Clock face,
  Light, Display > Night mode, Time, System), click = next / hold = OK, hold progress bar, hint
  lines, live face preview (hours and minutes in the face plus name), times field by field,
  percent values. `components/text` now renders scenes (text runs, rectangles, frames) and sends
  only the rows that changed; word wrap and marquee are pure and host-tested. Input: max clicks
  switchable at runtime (1 in the menu, so clicks act at once), hold time readable for the bar.
  Clock: click = next face with name, double click = backlight on/off (12/24 h and leading zero
  moved into the menu). `menu.style` 0 = text strip (scrolling), 1 = tiles. Host tests: 90.
  Also covers P8.1 (face first in the menu, left/right change the face) once verified.
  Hardware test (IPSTube): tiles readable, hold bar and instant clicks fine, face preview works.
  Feedback and fixes: hints too dark (secondary colour brighter); a time was squeezed into one
  tile and wrapped, the field being set was unclear -> own time view across all panels (HH MM
  on four panels, active field blinks with a bar under it, field name and hint beside); face
  name white from the menu but amber from the clock -> one colour. Text prefers fewer lines and
  never splits words unless nothing fits. New power-user settings (console now, REST later):
  `menu.color`, `menu.dim`, `menu.edit` (0xRRGGBB), `menu.blink` (ms, 0 = off), `menu.timeout`
  (s), `clock.namems` (ms, 0 = no name after a face change).

- 2026-12-03 – P3.6–P3.8 (software, not yet on the clock) – `main/ui.c` replaces `clock_mode.c`:
  one UI task owns the displays and switches between clock and menu; button events are queued
  from the input task. `components/text`: own stroke font (geometry, any size, anti-aliased, no
  font files) and a screen of two text rows, one character per panel. `components/menu`: pure
  menu logic with host tests. Menu: FACE, BRIGHT, 24H, LEAD 0, LED, LED BR, COLOR, NIGHT,
  N FROM, N TO, N BRIG, N LED, HOUR, MINUTE, EXIT; values are saved at once, 30 s without input
  leaves. BRIGHT and LED BR change the level of the current period (night levels at night), so a
  change made at night stays for the following nights - this replaces the temporary override
  idea of P3.7. Hold in the clock opens the menu (was: backlight on/off). The user asked to plan
  a graphical, animated menu that can be switched off (P8.2).
- 2026-12-03 – P2.7 done – D-010: own compositor, no LVGL. Size spike (throw-away project, not
  flashed): LVGL 9.6.0, one 135×240 display with a 24-row partial buffer, Montserrat 14/28, label,
  slider, roller: image 423 KB, static DRAM 86 KB (`.bss` 75 KB, of it 64 KB LV_MEM_SIZE). LVGL
  frame times were not measured on the clock. Also prepared for the next hardware run: CPU
  240 MHz on ESP32/S2/S3 (IDF default 160 MHz; C3 stays 160), file source without `fseek` on
  sequential reads plus a 4 KB stdio buffer, and decoding the next 16 rows while the DMA sends
  the previous ones (`display_area_write_async`). Measured on the clock (`face bench`, mean draw
  per digit / six different digits, before -> after): minimal 22 -> 16 ms / 133 -> 99 ms,
  seg7-white 20 -> 16 / 122 -> 98, neon-outline 30 -> 20 / 178 -> 116, vfd 33 -> 23 / 193 -> 128,
  in14 37 -> 26 / 216 -> 152, nixie-glow 44 -> 28 / 258 -> 166 (nixie-glow and in14 are larger
  now: full panel, dithered). About 16 ms is the floor: SPI at 40 MHz needs 13 ms for a full
  panel, decoding is now hidden behind the transfer except for the photo-like faces. Heap
  unchanged (266 KB free).
- 2026-11-30 – P2.8 done (IPSTube Gen1) – PWM dimming confirmed by the user: even on all six panels,
  level 0 looks off, panels stay dark until the first time is drawn. Software dimming works, but
  loses colour gradients at low levels (RGB565); it stays a fallback (`disp.hwdim off`). Night levels
  now apply to the displays (not yet watched over a real night), `disp.bright` acts within a second.
- 2026-11-30 – P2.6 done (IPSTube Gen1, CPU 160 MHz = IDF default, flash DIO 40 MHz, SPI 40 MHz, faces
  on LittleFS). Per digit, mean decode / mean draw (draw = decode + transfer + fill), then six
  different digits: seg7-white 4.0 / 20 ms, 122 ms; minimal (embedded) 5.5 / 22 ms, 133 ms;
  neon-outline 13 / 30 ms, 178 ms; vfd 18 / 33 ms, 193 ms; in14 21 / 37 ms, 216 ms;
  nixie-glow 25 / 44 ms, 258 ms. Same glyph on all six panels costs the same as on one.
  Encodings, decode of one neon glyph (127x203) from storage: RAW565 24.8 ms (51.6 KB), RLE565
  26.3 ms (39.7 KB), RLE_PAL8 20.4 ms (22.6 KB), DEFLATE565 9.4 ms (8.6 KB), DEFLATE_PAL8 11.0 ms
  (7.1 KB). Reading from LittleFS (about 2 MB/s) dominates, so the smallest encoding is also the
  fastest or close to it; choosing the smallest per glyph stays right. Free heap 266 KB (minimum
  240 KB during an upload), largest block 128 KB, constant over face changes. Follow-ups for
  P3.7/transitions: CPU at 240 MHz, decode while the DMA sends (now sequential), larger storage reads
  (`etf_source_from_file` seeks before every small read).
- 2026-11-30 – P1.7 follow-up – Photos of `neon-outline` on the panels: the halo looked stamped, with
  hard-edged coloured bands. Causes: RGB565 steps (each channel drops to 0 at another place), 8-bit
  blur in the generator, and the panel showing dark steps brighter than a monitor. Glow styles are
  now dithered to RGB565 and the neon halo fades out completely; check dark gradients on a real
  panel, not only on a monitor. The user chose the narrow halo (`halo` 0.4, `halo_width` 1.0).
  Macro photos also showed small holes in the tubes of 2 and 4: Pillow's `joint="curve"` leaves
  wedges open on thick curves. `stroke_mask` now draws the round joins itself (all styles, the
  embedded `minimal` was regenerated); `test/tools/test_stroke.py` guards it.
  The drawn glass, plates and rods of `nixie` and the end plates of `in14` read as a border on the
  panels (the clocks have real glass); they are now optional (`frame`, `plates`, off by default).
  `nixie-glow` and `in14` confirmed on the clock; `vfd` got a black background and a fading glow.
- 2026-11-30 – P4.8 (parts) – LittleFS `storage` partition (joltwallet/littlefs, never formatted
  automatically), `clock.face` with fallback to the embedded face, `tools/storage_image.py`,
  `face list/set/bench/test/put/rm` on the console; `tools/face_upload.py` stores a face on the
  running clock (83 KB in 17.5 s). The start-up test pattern became `face test`. Open: quota,
  formatting an empty partition, initial image in the release.
- 2026-11-30 – P2.5 done (IPSTube Gen1) – After the BGR/offset fix: colours, position, digit order
  and the running clock confirmed by the user; no flicker or stutter, also with three digits
  changing at once. Serial console works (`time`, `tz`, `heap`, `config`); `tz set` applies live
  and newlib parses quoted numeric zone names (`<-05>5`). DST transitions are still only tested
  with glibc. RTC about 16 s ahead of the PC clock (reference for a drift check). P2.6 open:
  only the fallback face (DEFLATE_PAL8) has been measured, not the other encodings.
- 2026-11-30 – P2.5 (first hardware run, IPSTube Gen1, ESP32-D0WDR2-V3 rev 3.1) – Black panels
  at first: the IDF SPI driver applies the mode-3 clock idle level with the first transaction
  while our manual CS was already active, so every init bit was shifted. Fixed with a NOP before
  any panel is selected (v1 does the same). No SWRESET: TFT_eSPI only sends it without an RST
  line – the earlier "byte by byte" claim for P2.4 was wrong. Photos then showed red/blue
  swapped and the image shifted by exactly (52, 40): the P2.1 note "Gen1 without offset, RGB"
  was wrong, TFT_eSPI sets CGRAM_OFFSET (and BGR) for every 135×240 panel. CS mapping and digit
  order are correct. Also confirmed: DS1302 read at boot, CET on newlib, button gestures, LED
  effect switching. Measured: ~5.1 ms decode per 135×240 fallback glyph, ~22 ms per digit
  incl. transfer, 23 ms for one glyph on all six panels, 274 KB free heap (largest block
  128 KB). Flashing: manual download mode (hold BOOT while plugging in), esptool with
  `--before no-reset --after no-reset`, everything in one call.
- 2026-11-28 – P4.4 (part) – `components/cli`: esp_console REPL (prompt `eth2>`) with
  `board [list|set]`, `config [list|get|set|reset]`, `tz [list [prefix]|set]`,
  `time [set YYYY-MM-DD HH:MM[:SS]]` (local time → system clock + RTC, source "manual"), `heap`,
  `reboot` (flushes pending settings first). Argument parsing is pure and host-tested (bools,
  decimal/0x numbers without octal surprises, dates incl. leap years). `wifi` commands follow
  with P4.1. App now 315 KB on esp32.
- 2026-11-28 – P3.6 (first clock) – `components/faceview` draws glyphs straight from `.etf`
  rows to the panels and redraws only changed digits (`clock_changed`); the area around the
  glyph rectangle is filled separately instead of clearing the whole panel first (avoids a
  black flash on every digit change). `main/clock_mode.c` shows the time once per second,
  updates night levels every minute (backlight now, display with P2.8). Provisional buttons
  until the menu: click = next backlight effect, double = 12/24 h, triple = leading zero,
  hold = backlight on/off. Boot order: display test (P2.5) → clock. Not yet run on hardware.
- 2026-11-28 – P3.4 – `components/backlight`: effects as pure functions of time (off, constant,
  rainbow 8 s cycle as in v1, pulse 2 s sine, breath 5 s exp-sine curve never fully dark),
  direction reversible, 4 host tests; driver via `espressif/led_strip` 3.1.1 (RMT, WS2812 GRB,
  40 frames/s) following the led.* settings, brightness override for night mode. First managed
  component: dependency locks are now one file per chip target (`dependencies.lock.<target>`
  via the DEPENDENCIES_LOCK build property) – a single lock file records its target and changed
  with every build for another chip. Host build links libm for the effects.
- 2026-11-28 – P3.3 – `components/hwclock` (named so because ESP-IDF already has an internal
  `rtc_init`): DS1302 3-wire driver over a small bus interface, tested against a bit-level
  simulation of the chip (command on rising edges, data out after falling edges, write
  protect) – round trip, halted oscillator, absent chip, 12-hour mode written by other
  firmware, year limits. The RTC keeps UTC; own `hwclock_tm_to_epoch` because newlib has no
  `timegm` (checked against gmtime over 2000–2099). Boot: system time from the RTC if not
  plausible; after each SNTP sync the RTC is updated (hook in timekeeping). `app_main` logs the
  local time to check the time zone on the chip.
- 2026-11-28 – P3.6/P3.7 (logic) – `components/clock`: time → six digits (12/24 h, optional
  leading zero of the hour, v1 digit index), PM flag, night window incl. wrap over midnight
  (start == end = never), night state where a manual display or backlight change lasts until
  the next day/night change (no hourly reset, backlight adjustable – v1 TODOs). 5 host tests.
  The clock mode itself (drawing faces, mode manager) needs the hardware bring-up first.
  `tools/wsl_test.sh` now mirrors by checksum without copying timestamps: restoring a file with
  its old mtime had left stale objects after a mutation check.
- 2026-11-28 – P3.5 – `components/input`: gesture recognition as a pure state machine
  (debounce 25 ms, click gap 320 ms, hold 700 ms, repeat 150 ms, max 3 clicks – the n-th click
  is reported without waiting), 10 host tests incl. contact bounce, spikes and timer
  wrap-around; mutation check (debounce 0) is caught. Trade-off: a single click is reported
  ~320 ms after release because a second click might follow. GPIO driver polls every 10 ms;
  `app_main` logs gestures until the clock mode exists, so the timings can be tried on the
  IPSTube.
- 2026-11-28 – P3.2 – Time zones: `tools/tz/gen_tz_table.py` reads the POSIX TZ footer of every
  TZif file in the `tzdata` package (pinned 2026.6 = IANA 2026f) – 597 names incl. link aliases
  (Europe/Kiev, US/Eastern, Asia/Calcutta), ~24 KB source, ~16 KB flash; Python test checks the
  committed table is current and every string is valid POSIX TZ. `tz_apply()` + `tk_init()`
  follow the `time.tz` setting live (unknown zone → UTC). Host tests verify DST transitions
  (Berlin, New York, Sydney), +5:30 and Chatham's +12:45/+13:45 with glibc; newlib on the chips
  should parse the same syntax incl. `<+1245>` names – to confirm on hardware. Zones with
  irregular rules (Morocco) use tzdata's POSIX approximation. SNTP wrapper compiled, started
  with the network in P4.1.
- 2026-11-28 – P3.1 – `components/config`: settings table (16 items: device name, time zone, NTP,
  12/24 h, leading zero, face, brightness, night mode, backlight), typed get/set with range and
  length checks, cache + delayed write (3 s after the last change, one NVS commit), change
  listeners, schema version with migration steps (a newer schema is read but never touched,
  a missing step fails instead of losing data). Storage behind a small backend interface: NVS
  on the chips, an in-memory backend for the 8 host tests (incl. a rename/rescale migration).
- 2026-11-28 – P1.7 (round 8) – Neon measured against the reference set (max channel by
  distance to the tube): the reference halo is a broad, almost flat band in fully saturated
  colour (~95 at 2–5 px, 88 at 8 px, 55 at 12 px, 28 at 18 px; body e.g. (185, 0, 0), halo
  (97, 0, 0)), core = tube colour lightened towards white. New shared neon light model (pure
  colour, dilated plateau halo + long tail); measured profile now close (e.g. 4: ref 107/81/39 vs
  ours 111/74/28 at 5/8/12 px). Retro rings: square-ended cuts so the tube really ends where the
  ring starts, rings hang off the end on the outside, hole breaks moved to the middle of long
  walls. Inner tubes (holes) get a much shorter gap and a slightly smaller ring that hangs into
  the hole, so small holes such as in the 8 stay almost closed.
- 2026-11-28 – P1.7 (round 7) – nixie-glow lighting rebuilt from measurements of the reference
  (mean colour by distance to the wire): a sharp yellow-white wire (254, 238, 178), orange-red
  at 1 px (214, 73, 31), deep red that falls off slowly (~150 at 5 px, ~118 at 10 px) and turns
  violet-red further out (blue ≈ green). Implemented as a light field (three blurs, calibrated to
  the measured falloff) mapped through a measured colour ramp; mesh, cathodes and rods are lit
  by that field, no soft orange halo around the wire. Measured result now within ~10 % of the
  reference in red. IN-14: 2 = the S-shaped 5 flipped top-to-bottom (not rotated), 1 a single
  straight wire. Retro neon: breaks cut only the one wall (narrow band instead of a large disc
  that removed neighbouring tubes), rings attached exactly at the tube end.
- 2026-11-28 – P1.7 (round 6) – Varisymbol after the ZM 1350 data sheet: segments never meet in
  the centre (`center_gap`), cursor chevron (element 17) below the digit (`cursor`). IN-14: the
  5 is now one flowing S after video stills of real tubes, the 2 is that cathode upside down.
  nixie-glow: deeper red gas with vignette, wider brighter wire with a stronger halo (new params
  wire, gas_level, vignette, exposure). Neon: crisp tube model (saturated body, white core,
  tight halo) for classic and retro; classic uses the anchored glyphs (single 3 tube, smooth
  6/9), darker night background; retro: a ring on every tube including the holes, new 4.
- 2026-11-28 – P1.7 (round 5) – `varisymbol-glow` after the reference set: the contrast comes
  from a deep-red cell light close to the bars (new params fill, fill_color, fill_radius,
  exposure, bar_boost) with dark corners. nixie-glow glyphs redrawn after the classic tube look
  (flattened 0 with straight sides, swung 2, angular 3, open 4 with slanted bar, slanted 5,
  straight tails on 6/9 instead of jagged curves, free space to the plates). Soviet 2 with a
  swung descent so the upside-down 2 serves as 5. Retro neon: exactly one hollow ring per tube,
  at the tube end on the outer wall; stronger, more saturated light. Open: a "realistic mesh"
  set that matches the photo-based reference.
- 2026-11-28 – P1.7 (round 4, user feedback) – 7-segment "block" presets redone: pointed
  segment ends meeting on the diagonal like the old LED set (the rectangle version looked like
  stacked bricks), uniform thickness, sizes matched to the reference; new `seg7-white` (thick,
  upright, centred 1). Neon retro: the tube now follows the outline of a bold block digit
  (outer and inner walls, holes) with breaks ending in hollow rings; tighter glow on all neon
  presets; classic neon without the electrode dots and clips. nixie-glow: own anchored glyph set
  (every digit passes the top and bottom centre, e.g. 4 with a centred stem, 6/7/9 ending
  centred) with violet weld rings on the support leads like real tubes.
- 2026-11-27 – P1.7 (round 3, user feedback) – varisymbol, vfd, minimal and hex 7-segment kept.
  in14 rewritten without glass bulb (the LCDs have their own glass): cylindrical honeycomb
  anode, cathode stack with IN-14 order 1-6-2-7-5-0-4-9-8-3 (front to back) – cathodes in front
  of the lit one become dark silhouettes, those behind are dimly lit and out of focus, the lit
  digit "jumps" in size with its depth; new close-up preset `nixie-mesh`; `in14-violet` removed
  (the violet light came from the clock's PCB LEDs). nixie-glow: slightly bent wire, depth jump,
  lead wires connecting the support points to the cathode, more visible cathode stack, hotter
  wire. New 7-segment "block" shape (old LED look) in red/green/gray/black-white. Neon: bent
  tube, gloss line, uneven brightness, clips; new playful `neon-retro` (angular tube paths,
  rings at tube ends, tilted digits, rainbow colours).
- 2026-11-27 – P1.7 (round 2) – Style `in14`: round tube seen from the front (glass with
  shoulder and exhaust tip, mica disc, support rods, coarse honeycomb anode in front of the
  digit, broad red-orange glow without white core, pins, optional underlight – preset
  `in14-violet` after a photo of a real IN-14 clock). Soviet glyph set: flat-top 3, 5 as an
  upside-down 2 and 9 as an upside-down 6 like the real tube (`soviet_5=false` for a normal 5).
  Nixie: support rods, out-of-focus cathode stack, glass highlights. Sizes at 135×240: in14
  164 KB, in14-violet 184 KB, nixie-glow 262 KB.
- 2026-11-27 – P1.7 (round 1) – Presets + `--set key=value` overrides; new styles `sevenseg`
  (LED, LCD), `vfd`, `varisymbol` (14-segment gas discharge in the manner of the Telefunken
  Varisymbol: frame with unsplit top/bottom, centre cross, four diagonals; digit mapping taken
  from reference pictures, rendering original), `neon` (tube with electrodes at open ends only,
  shadow on a textured wall). Sizes at 135×240: minimal 16 KB, LCD 18 KB, 7-seg LED 52–68 KB,
  varisymbol 92 KB, VFD 108 KB, neon 116 KB, nixie 252 KB. Next: nixie realism, round
  IN-14-style tube and a Soviet-style glyph set (5 = rotated 2).
- 2026-11-26 – P2.4 – `components/display`: SPI via `esp_lcd_panel_io` without hardware CS
  (6 panels exceed the CS lines of the SPI peripheral; the other clocks use 74HC595 / I2C
  expanders anyway), CS backend `gpio` (hc595 / i2c expander → Phase 7), own ST7789 init
  ported byte by byte from v1 (the IDF ST7789 driver only sends a minimal init without
  gamma/VCOM/porch), shared reset, panel power via the enable pin (on/off; PWM in P2.8),
  streaming API `display_area_begin/write/end` that blocks until each DMA transfer is done.
  `panel.c` (init sequence, window + offsets) is host-tested with a recording mock (6 tests).
  `main/display_test.c` prepares P2.5/P2.6: colour per digit, then digit index from the
  fallback face with draw timing. Not yet run on hardware.
- 2026-11-26 – P2.1–P2.3 – `components/board`: profile struct (panel, SPI, CS backend, dimming,
  LEDs, input, RTC, buzzer, digit order), table with `ipstube_gen1`, validation (pin exists on
  the chip, not a flash pin, no input-only pin as output, no pin used twice except shared I2C
  bus lines), selection stored id → build default → none (display untouched). v1 details: Gen1
  panels run without CGRAM offset and with RGB order, while EleksTube/IPSTube S3 use offset
  (52, 40) and BGR – TFT_eSPI couples CGRAM_OFFSET to BGR; ST7789 uses SPI mode 3. To verify on
  hardware in P2.5. Boards without Q1 transistor (no hardware dimming) and the optional LED
  stripe (34 LEDs) become runtime options (P2.8 / P3.4), not separate profiles.
- 2026-11-26 – P1.6 – Built-in faces (11 glyphs: 0–9 + blank), totals per encoding:

  | Face | Size | RAW565 | RLE565 | PAL8_RLE | DEFLATE565 | DEFLATE_PAL8 | .etf |
  |---|---|---|---|---|---|---|---|
  | nixie-glow | 135×240 | 680 KB | 520 KB | n/a | 254 KB | n/a | **252 KB** |
  | nixie-glow | 80×160 | 270 KB | 239 KB | n/a | 126 KB | n/a | **125 KB** |
  | minimal | 135×240 | 398 KB | 52 KB | 34 KB | 21 KB | 16 KB | **16 KB** |
  | minimal | 80×160 | 168 KB | 36 KB | 23 KB | 13 KB | 10 KB | **11 KB** |

  Smallest encoding: DEFLATE565 for photo-like faces, DEFLATE_PAL8 for flat faces (anti-aliased
  edges of one hue stay below 256 colours). `minimal` embedded as fallback (D-021, app +30 KB);
  `app_main` verifies and decodes it at boot and logs timing. `tinfl_decompress` links from ROM
  on esp32 (0x4005ef30) and esp32c3 (0x400000f4). etf API: work buffer no longer needs 8-byte
  alignment (decoder aligns itself). Digit 5 stem now runs straight into the bowl (kink visible
  with thick strokes).
- 2026-11-26 – P1.2 – `components/etf`: parser + streaming row decoder for all 5 encodings,
  memory and FILE sources, work buffer 256 B (+512 B palette, +~11 KB tinfl state + 4 KB dict
  for DEFLATE). Host build uses miniz 1.14 `tinfl` (public domain) against the ROM header; that
  header hardcodes Xtensa options and redefines them on x86 → included as SYSTEM dir on linux.
  Shared fixtures `test/host/fixtures` (24 cases, 116 KB) from `generate.py`; Python and C must
  classify them identically and decode to the same `.expect` pixels. Mutation check showed that
  a disabled row-bounds check still "passed" (overflow, then the expected error) → host tests
  now run with ASan + UBSan (alignment check off: miniz.h enables unaligned loads only on x86).
  CPython on Windows ships zlib-ng 2.2.4, Linux zlib 1.3: DEFLATE bytes differ, so fixture
  freshness is checked on decoded content, and P4.7 parity is defined on pixels.
- 2026-11-26 – P0.8 – Local tests via WSL Ubuntu 24.04 (same base as the CI container) with
  ESP-IDF v6.1.1 in `~/esp/esp-idf`. `tools/wsl_test.sh` rsyncs the Windows working tree to
  `~/dev/EleksTubeHAX2` and runs Python + host tests: first run 23 s, incremental 9 s (Python
  tests 5.8 s vs. 15 s on native Windows). The ESP-IDF clone needed `http.version=HTTP/1.1`
  after an HTTP/2 stream abort.
- 2026-11-26 – P1.3–P1.5 – `tools/etf/etf.py` (encode/info/decode + reference decoder), 15 unit
  tests in `test/tools` (round trip per encoding, RLE row boundaries, 4 KB DEFLATE window, byte
  order, truncation, bit flips, fuzzed pixel streams; ~15 s). Tests found three spec/impl gaps:
  glyph table was not CRC-protected (→ `header_crc` now covers header + table + metadata),
  zlib errors leaked, trailing padding hid truncation. Nixie face 135×240 encodes to 241 KB,
  all glyphs DEFLATE565, cropping trims uniform borders automatically. CI now encodes the
  nixie face in both sizes as artifact.
- 2026-11-26 – P1.1 – `docs/FORMAT_ETF.md` v1.0. Size estimate on the generated nixie face
  (135×240, 10 glyphs, 830 colours in glyph 0): RAW565 633 KB, RLE565 525 KB, PAL8 (lossy)
  321 KB, PAL8_RLE 303 KB, DEFLATE565 lossless 321/258/240/232 KB at window 512 B/1 KB/4 KB/
  32 KB, DEFLATE_PAL8 220 KB. Byte-plane splitting made DEFLATE worse (275 KB). → D-020: add
  DEFLATE encodings with 4 KB window, drop QOI. 4 MB variant storage (896 KB) holds ~3 nixie
  sets; flat faces are much smaller.
- 2026-11-26 – P0.7 – GitHub ruleset "main protection" active: PR required (0 approvals), required
  check `CI ok` (aggregate job over firmware, host tests, tools), no force-push / deletion, no
  bypass. CI container `espressif/idf:v6.1.1` is Ubuntu 24.04 → local WSL should use
  Ubuntu 24.04 for comparable host tests. Work continues on `feature/phase1-etf`.
- 2026-11-26 – P0.7/P0.8/P0.9 – CI green: 7 variants in the `espressif/idf:v6.1.1` container
  (~2.5 min each, parallel), artifacts with merged binary per variant, host tests, clang-format
  check (pinned 21.1.8 via pip), nixie faces as artifact. The ESP-IDF `linux` target is still
  *preview* in v6.1.1 (`tools/host_test.py` falls back to `--preview`). Host tests cannot run on
  native Windows; this machine has no WSL yet. Actions bumped to checkout/setup-python/
  upload-artifact v7 (Node 20 deprecation). GitHub `main` has no branch protection yet.
- 2026-11-26 – P1.7 (started) – v1 nixie face is very likely a stock photo (identical faces in all
  vendor firmwares) → D-018: no v1 faces. Prototype `tools/facegen/nixie.py` renders an own
  nixie set at 135×240 in <1 s (4× supersampling, layered Gaussian glow, red gas fill, hex mesh,
  dim unlit cathodes). Python deps in `tools/requirements.txt`, local `.venv`.
- 2026-11-26 – P0.6 – `AGENTS.md` adapted from v1: commit only on request and on feature
  branches, build yes / flash only on request, no local values in tracked files (`.local/`),
  weakest board never the baseline, roadmap/decision workflow. v1 fork/upstream rules dropped
  (v2 is its own repository).
- 2026-11-26 – P0.5 – `NOTICE.md` with origin projects and v1 contributors (from v1 git history
  and README §9), README with build + credits. Licence identifier `GPL-3.0-or-later` (v1 only
  ships the GPL-3.0 text, no "only/or later" statement). Origin/licence of the v1 clock-face
  graphics is unknown – added as acceptance criterion to P1.6.
- 2026-11-26 – P0.3 – 7 variants build via `tools/build.py --all` (D-016/D-017). Default QIO 80 MHz,
  only `esp32-8MB-dio` (IPSTube Gen1) uses DIO 40 MHz. `flash_args` shows `dio` for QIO images –
  expected: the ROM loads in DIO, the 2nd-stage bootloader switches to QIO. Bootloader free space
  with offset 0x9000: esp32 QIO 0x1450 (16 %; at 0x8000 it would have been only 0x450),
  esp32 DIO 0x1AD0, s2 0x2630, s3 0x39B0, c3 0x3BB0. Changing variant/defaults files needs
  `--clean`.
- 2026-11-26 – P0.2/P0.4 – Skeleton builds for esp32, esp32s2, esp32s3, esp32c3 (separate
  `build/<target>` dirs with `-D SDKCONFIG=build/<target>/sdkconfig`). Empty app 121–150 KB.
  **Note:** esp32 bootloader has only 0xAD0 bytes (10 %) free below the 0x8000 partition-table
  offset – enabling bootloader features (rollback, verbose logs, secure boot) may require moving
  the partition table offset to 0x9000+ in P0.3. `.vscode/settings.json` is machine-specific
  (EIM path) and stays untracked. First full 4-target build takes >10 min.
- 2026-11-26 – P0.1 – ESP-IDF v6.1.1 installed via EIM (targets esp32, s2, s3, c3); activate with
  the EIM PowerShell profile script. `gh` installed, login pending (user).
- 2026-11-26 – plan created.
