# REST API

HTTP on port 80 of the clock, JSON bodies (`Content-Type: application/json`) unless noted. The
clock is found as `<host>.local` via mDNS (service `_http._tcp`); the host name is
`lower(dev.name)-<last 3 MAC bytes>`; while `dev.name` is empty the board's own name is used as in
v1, e.g. `ipstube-<mac3>` (D-029). The console
command `wifi` shows it.

Implementation: `components/api`. Decisions: D-008 (REST is the primary interface), D-023
(authentication).

## Web UI

Every `GET` outside `/api` returns the web UI (P4.6, `web/`): one gzip-compressed page embedded
in the firmware, so it is updated together with it. It uses only the endpoints below.

## Authentication

Without a password (setting `api.pass` empty, the default) every request is accepted. With a
password, every `/api` request needs HTTP Basic authentication; the user name is ignored:

```sh
curl -u admin:PASSWORD http://elekstube-a1b2c3.local/api/status
```

A missing or wrong password is answered with `401` and `WWW-Authenticate: Basic`. The clock
serves plain HTTP: the password protects against changes from other devices in the home
network, not against someone who can read its traffic.

Secret settings (`wifi.pass`, `api.pass`) are never returned. They can be written like any
other setting.

## Errors

Errors carry a status code and `{"error": "<message>"}`: `400` invalid request or value, `401`
password required, `404` unknown setting or face, `503` WiFi busy (scan) or storage not mounted, `507` storage full,
`500` other.

## Endpoints

| Method | Path | Purpose |
|--------|------|---------|
| GET | `/api/status` | Name, version, board, active face, uptime, time, WiFi |
| GET | `/api/system` | Version, image variant, ESP-IDF, build date, chip, board, uptime, reset reason, heap |
| POST | `/api/system/reboot` | Save pending settings and restart (after ~0.5 s); `?safe=1`: into safe mode |
| GET | `/api/log` | Last log lines as text, across restarts |
| GET | `/api/system/coredump` | Core dump of the last crash (raw flash format, `404` if none) |
| DELETE | `/api/system/coredump` | Erase the stored core dump |
| GET | `/api/boards` | Board profiles for this chip, the active and the stored one |
| PUT | `/api/board` | Store the board profile (`{"id": "..."}`), applies after a restart |
| POST | `/api/system/factory-reset` | All settings to defaults, then restart (`{"confirm": true, "faces": false}`) |
| GET | `/api/ota` | Firmware slots, versions and update state |
| POST | `/api/ota` | Firmware update (app image as the body), then restart |
| GET | `/api/update` | Online update: newest release, progress, last error |
| POST | `/api/update/check` | Look for a new release (in the background) |
| POST | `/api/update/install` | Install the newest release (in the background), then restart |
| GET | `/api/config` | All settings as an object key → value (secrets left out) |
| PATCH | `/api/config` | Change settings |
| GET | `/api/config/schema` | All settings with type, value, default, limits and help |
| GET | `/api/timezones` | Known time zone names (for `time.tz`) and the tzdata version |
| GET | `/api/faces` | Available faces, active face and the `clock.face` setting |
| PUT | `/api/faces/<name>` | Upload a face (`.etf` file as the body) |
| DELETE | `/api/faces/<name>` | Delete a face |
| POST | `/api/storage/format` | Erase all stored faces (`{"confirm": true}`) |
| GET | `/api/wifi` | WiFi state |
| POST | `/api/wifi` | Store network credentials and connect |
| GET | `/api/wifi/scan` | Networks in range (takes ~2 s) |


### GET /api/status

```json
{"name": "IPSTube H401/H402 (Gen1, ESP32)", "version": "a1b2c3d", "board": "ipstube_gen1",
 "face": "nixie-glow", "uptime": 3600, "display": {"width": 135, "height": 240, "hwdim": true,
 "hwdim_setting": true, "trypwm_setting": false},
 "backlight": {"stripe": false}, "time": {"local": "2026-12-04T10:15:00", "utc": 1796379300, "source": "ntp"},
 "wifi": {"state": "connected", "ssid": "Home", "ip": "192.168.1.20",
          "host": "elekstube-a1b2c3", "rssi": -62, "retries": 0, "reason": 0,
          "disconnects": 0}}
```

`time.source`: `none`, `rtc`, `ntp` or `manual`. `wifi.state`: `off`, `not set up`,
`connecting` or `connected`; `reason` is the last disconnect reason of ESP-IDF
(`wifi_err_reason_t`); `disconnects` counts lost connections since the start (P5.8).
`display.hwdim` is true when the board can dim the panels by PWM. `display.hwdim_setting` and
`display.trypwm_setting` tell whether the settings `disp.hwdim` (IPSTube Gen1: the dimming transistor
may be missing) and `disp.trypwm` (PWM not proven on this board) have an effect.
`backlight.stripe` is true when the clock drives an LED stripe besides the LEDs of the tubes
(`led.count` above 6); only then the settings `led2.*` have an effect.

In safe mode (P5.3) the answer also has `"safe_mode": {"crashes": 3}` (0 when it was requested
with `POST /api/system/reboot?safe=1`), `face` is empty and `display` is missing. Safe mode
follows three crash resets in a row (panic, watchdog, brownout), each within the first minute
after start; it runs network, setup network, API, web UI and console only. A restart leaves it.

### Board profile

`GET /api/boards`:

```json
{"active": "ipstube_gen1", "stored": "", "safe_mode": false,
 "boards": [{"id": "ipstube_gen1", "name": "IPSTube H401/H402 (Gen1, ESP32)"}]}
```

`stored` is empty while the build default is used. `PUT /api/board` with `{"id": "..."}` stores
a profile of this chip (`400` otherwise); it applies after a restart.

### Log

`GET /api/log` returns the last log lines (6 KB, about 80 lines) as plain text. They live in RTC
memory and survive restarts and crashes, not a power loss; every start is marked:

```text
==== start of a1b2c3d, reset reason 6: CRASH (task watchdog) ====
I (289) main: EleksTubeHAX2 a1b2c3d (IDF v6.1.1), chip model 5 rev 4, 1 core(s)
```

With the setting `log.syslog` (`host` or `host:port`, default port 514) the clock also sends every
line to a syslog server (UDP, RFC 5424, host name = the clock's network name). After a crash the
lines that were still waiting follow once WiFi is back. The messages have no time stamp of their
own and are not encrypted.

### Crash reports (core dump)

After a crash the firmware stores a core dump (P5.7). `GET /api/system` then contains

```json
"coredump": {"size": 19584, "reason": "abort() was called at PC 0x400e7c2f on core 0",
             "task": "console_repl", "pc": "0x4008c145", "backtrace": "0x4008c145 0x4008c111 ...",
             "elf_sha256": "133ad8a07..."}
```

`GET /api/system/coredump` downloads it as stored in flash; decode it with the ELF file of the
same build (`elf_sha256` identifies it):

```sh
python -m esp_coredump info_corefile -t raw -c coredump.bin build/<variant>/elekstubehax2.elf
```

`DELETE /api/system/coredump` erases it (the next crash overwrites it anyway).

### POST /api/system/factory-reset

Body `{"confirm": true}` resets every setting to its default (WiFi credentials and the password
included) and restarts after ~0.5 s; the clock then opens its setup network. `"faces": true`
also erases the stored faces. The board profile is kept (D-025). Without the confirmation the
answer is `400`. Without network access: hold the mode button from power-on for 10 s.

### Firmware update

`POST /api/ota` with the app image of the **same image variant** as the body
(`build/<variant>/elekstubehax2.bin`, `Content-Type: application/octet-stream`):

```sh
curl -X POST --data-binary @build/esp32-8MB-dio/elekstubehax2.bin http://<host>/api/ota
```

The first 288 bytes are checked before anything is written: project, chip and flash settings
(mode, speed, size) must match the running firmware, so an image for another variant is refused
with `400`. The image goes into the other app slot and is verified (checksum and SHA-256) at the
end; on success the answer is `{"ok": true, "version": "...", "restarting": true}` and the clock
restarts after ~0.5 s. Only one update runs at a time (`409` otherwise). Writing ~1 MB takes
about half a minute on the IPSTube.

The new firmware confirms itself once display, clock and REST API have run for 30 s. If it
resets before that (crash, watchdog, power loss), the bootloader starts the previous firmware
again. This needs a bootloader built with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`
(`rollback_supported`); the bootloader itself is only replaced over USB.

`GET /api/ota`:

```json
{"running": "ota_1", "version": "a1b2c3d", "variant": "esp32-8MB-dio", "state": "pending",
 "other": "ota_0",
 "other_version": "9f8e7d6", "rollback_possible": true, "rollback_supported": true,
 "busy": false}
```

`variant` is the image variant (`variants/<name>.sdkconfig`, P5.5); a release offers one app
image per variant. `state`: `valid` or `pending` (not confirmed yet). `other_version` is empty if
the other slot holds no valid firmware.

### Online update (GitHub Releases)

The clock can fetch its firmware from the newest release itself (P5.2, D-027). It reads
`manifest.json` of the release (written by `tools/release_assets.py`), compares the version with
its own and downloads the app image of its variant over HTTPS; the image goes through the same
checks as an upload, and its SHA-256 must match the manifest. Afterwards it restarts and confirms
the new firmware as above (rollback if it does not start properly).

`POST /api/update/check` and `POST /api/update/install` start the work in the background and
answer `202` (`409` while one runs); follow it with `GET /api/update`:

```json
{"state": "downloading", "running": "v0.2.0", "variant": "esp32-8MB-dio", "latest": "v0.3.0",
 "available": true, "auto_ok": true, "mode": 1, "repo": "Martinius79/EleksTubeHAX2",
 "checked": 1796400000, "done": 524288, "total": 1293904, "error": ""}
```

`state`: `idle`, `checking`, `downloading` or `restarting`. `available`: the newest release is
newer than the running firmware; over a development build (a version that is no release tag) any
release can be installed by hand, but never an older one. `checked` is the Unix time of the last
successful check (0: none). `error` holds the last failure, e.g. `release not found (HTTP 404)`.

Settings: `upd.mode` 0 = only on request (default), 1 = check daily, 2 = check daily and install
between 02:00 and 05:00 local time; automatic installs only replace clean release builds
(`auto_ok`). `upd.repo` is the release source: a GitHub repository `owner/name`, or the URL of a
directory with `manifest.json` and the images (`http(s)://host/path/`, for self-hosting; over plain
HTTP only the SHA-256 from the manifest protects the image). The console has `update [check |
install]`.

### GET /api/config, PATCH /api/config

`GET` returns every setting except secrets:

```json
{"dev.name": "", "wifi.on": true, "wifi.ssid": "Home", "time.tz": "Europe/Berlin",
 "clock.24h": true, "disp.bright": 255, "...": "..."}
```

`PATCH` takes an object with the settings to change; `null` sets a setting back to its default.
Types must match: `true`/`false` for bool, a whole number within the limits for int, a string
up to `max_len` for str. All values are checked before anything is changed: if one is invalid,
nothing is changed and the error names the key. The answer is the complete object as for `GET`.

```sh
curl -X PATCH -d '{"disp.bright": 128, "clock.24h": false}' http://<host>/api/config
curl -X PATCH -d '{"time.ntp": null}' http://<host>/api/config      # back to the default
```

Settings take effect at once; they are written to flash 3 s after the last change. `time.tz`
must be one of the names from `GET /api/timezones` (`{"version": "2026a", "zones": [...]}`).

### GET /api/config/schema

An array with one entry per setting:

```json
[{"key": "disp.bright", "type": "int", "value": 255, "default": 255, "min": 0, "max": 255,
  "help": "Display brightness"},
 {"key": "wifi.pass", "type": "str", "secret": true, "set": true, "max_len": 63,
  "help": "WiFi password"}]
```

`type` is `bool`, `int` or `str`. Secrets have `secret` and `set` instead of `value` and
`default`.

### Faces

`GET /api/faces`:

```json
{"active": "nixie-glow", "setting": "nixie-glow", "faces": ["minimal", "nixie-glow", "vfd"],
 "storage": {"mounted": true, "total": 1966080, "used": 1040384}}
```

`storage` is the face storage in bytes; `mounted` is false when the partition is unreadable
(never formatted or damaged) - then only the embedded face exists until it is formatted.

The embedded face `minimal` is always listed and cannot be replaced or deleted. To switch
faces, set `clock.face` via `PATCH /api/config`.

`PUT /api/faces/<name>` with the `.etf` file for the panel size of this clock as the body
(`Content-Type: application/octet-stream`, at most 1 MB). The file is checked before it replaces
a face of the same name; the answer is `201` with `{"ok": true}`. Uploads that do not fit into
the free space (minus 8 KB kept for the file system) are refused up front with `507`; the
upload needs room for the new file while a face of the same name still exists.

```sh
curl -X PUT --data-binary @nixie-glow_135x240.etf http://<host>/api/faces/nixie-glow
```

`DELETE /api/faces/<name>` removes a face; if it was active, the embedded face is shown.
Deleting the embedded face answers `400`, an unknown face `404`.

`POST /api/storage/format` with `{"confirm": true}` erases the storage partition and mounts the
empty file system (also repairs an unreadable one). Every stored face is gone; the embedded face
is shown. Without the confirmation the answer is `400`. The console offers the same as
`storage format yes`.

### WiFi

`GET /api/wifi` returns the `wifi` object of `/api/status`. `GET /api/wifi/scan` returns the
networks, strongest first:

```json
[{"ssid": "Home", "rssi": -58, "open": false}]
```

`POST /api/wifi` with `{"ssid": "Home", "password": "..."}` stores the credentials (password
optional for open networks) and connects; the clock may change its IP address.
