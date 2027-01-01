# MQTT and Home Assistant

The clock connects to an MQTT broker and announces itself to Home Assistant through MQTT
discovery (Phase 6, D-028). Off by default.

## Setup

Settings (web UI *Settings > Home Assistant (MQTT)*, `PATCH /api/config` or console
`config set <key> <value>`):

| Key | Default | Meaning |
|-----|---------|---------|
| `mqtt.on` | `false` | Connect to the broker |
| `mqtt.url` | – | `mqtt://host[:port]`, or `mqtts://host[:port]` for TLS (server certificate checked against the ESP-IDF certificate bundle). Without a protocol the clock uses `mqtt://`, with port 8883 `mqtts://`. Names such as `core-mosquitto` only work inside Home Assistant |
| `mqtt.user`, `mqtt.pass` | – | Credentials (the password is never sent out by the API) |
| `mqtt.base` | `elekstubehax2` | First part of the clock's topics (v1 used `elekstubehax`) |
| `mqtt.disc` | `homeassistant` | Home Assistant discovery prefix; empty: no discovery messages |

A change of a `mqtt.*` setting reconnects after one second. The console command `mqtt` shows
the connection state and the last error.

## Topics

`<id>` is the clock's host name, e.g. `ipstube-a1b2c3`: `lower(dev.name)-<mac3>`, or the
board's own name as in v1 while `dev.name` is empty (see API.md, D-029).

| Topic | Direction | Content |
|-------|-----------|---------|
| `<base>/<id>/status` | clock → | `online` / `offline` (retained; `offline` is the last will) |
| `<base>/<id>/state` | clock → | one JSON object with every value (retained), see below |
| `<base>/<id>/<entity>/set` | → clock | command for one entity |
| `<disc>/<component>/<id>/<entity>/config` | clock → | discovery (retained) |
| `<disc>/status` | → clock | Home Assistant's `online`: the clock sends discovery and state again |

Discovery is sent on every connection, when Home Assistant reports `online`, and when the list
of clock faces changes (upload or delete; checked with every state message, so within 60 s),
so the face options stay current.

The state is sent after every change (changes within 0.3 s are combined into one message, so a
scene that sets several values gives one update) and every 60 s:

```json
{"display": {"on": true, "brightness": 255, "effect": "nixie-glow"},
 "backlight": {"on": true, "brightness": 128, "effect": "Constant", "r": 255, "g": 96, "b": 0},
 "face": "nixie-glow", "format_24h": true, "leading_zero": true,
 "clock_digits": "With seconds", "colon_blink": true, "am_pm": true,
 "date": "Off", "date_every": 60, "date_secs": 5, "date_format": "Day month year", "night_mode": true,
 "night_from": "22:00", "night_to": "07:00", "night_display": 20,
 "night_leds": 10, "night_effect": "As by day", "led_color2": "Red", "led_speed": 100, "led_chime": false,
 "hw_dimming": true, "time_zone": "Europe/Berlin",
 "rssi": -61, "uptime": 3600, "ip": "192.0.2.7", "storage_free": 676,
 "fw": {"installed": "v0.3.0", "latest": "v0.3.0", "progress": null, "error": ""}}
```

Values are in Home Assistant units: percent for the night levels (settings 0-255),
"HH:MM" for times (settings in minutes after midnight).
`fw.latest` is the newest release only when one can be installed (P5.2); otherwise it equals
`fw.installed`, so Home Assistant offers no update. `fw.progress` is the percentage while an update
is being installed, otherwise `null`; `fw.error` says why the last check or install failed.

## Entities

| Entity | Type | Command payload | Setting |
|--------|------|-----------------|---------|
| `display` | light (template schema): on/off, brightness, effect = clock face | `{"state": "on", "brightness": 0-255, "effect": "<face>"}`, `{"state": "off"}` | `disp.on`, `disp.bright` / `night.bright`, `clock.face` |
| `backlight` | light: on/off, brightness, RGB colour, effect | `{"state": "on", "brightness": n, "r": n, "g": n, "b": n, "effect": "Constant"}` | `led.mode` (off = 0; effects Constant, Rainbow, Pulse, Breath, Gradient, Nixie glow, Colour wave, Seconds, Digit flash, Candle, Sparkle, Scanner, Duo scanner), `led.bright` / `night.led`, `led.color` |
| `face` | select | face name | `clock.face` |
| `format_24h` | switch | `ON` / `OFF` | `clock.24h` |
| `leading_zero` | switch | `ON` / `OFF` | `clock.lead0` |
| `clock_digits` | select: time with seconds, or four digits with a colon | `With seconds`, `HH:MM left`, `HH:MM right` | `clock.digits` (0, 1, 2) |
| `colon_blink` | switch, only with `HH:MM` | `ON` / `OFF` | `clock.blink` |
| `am_pm` | switch, only with `HH:MM` in 12-hour format | `ON` / `OFF` | `clock.ampm` |
| `date` | select: show the date | `Off`, `Alternating`, `Date only` | `date.mode` (0, 1, 2) |
| `date_every`, `date_secs` | number, s: alternating once in `date_every` seconds for `date_secs` seconds | `10`-`3600`, `1`-`60` | `date.every`, `date.secs` |
| `date_format` | select | `Day month year`, `Month day year`, `Year month day` | `date.format` (0, 1, 2) |
| `night_mode` | switch | `ON` / `OFF` | `night.on` |
| `wifi_signal` | sensor (diagnostic, dBm) | – | – |
| `uptime` | sensor (diagnostic, s) | – | – |
| `night_from`, `night_to` | text `HH:MM` | `23:30` | `night.start`, `night.end` |
| `night_effect` | select: backlight effect at night | `As by day`, `Off` or an effect of `backlight` | `night.mode` (-1, 0, 1-13) |
| `night_display`, `night_leds` | number, % | `0`-`100` | `night.bright`, `night.led` |
| `led_color2` | select: second colour | `Orange`, `Light orange`, `Warm white`, `White`, `Blue`, `Purple`, `Pink`, `Red` (the default colours of the light dialog in Home Assistant), `Yellow`, `Green`, `Cyan`; shows `Custom` for any other colour | `led.color2` |
| `led_speed` | number, %: speed of the moving effects, also pulse, breath and rainbow | `10`-`400` | `led.speed` |
| `led_reverse` | switch: effects run from right to left | `ON` / `OFF` | `led.rev` |
| `stripe` | light, only on clocks with an LED stripe (`led.count` above 6; elsewhere the topic is emptied, also for the next two) | as `backlight`, plus the effect `As the tubes` | `led2.mode` (off = 0, as the tubes = -1), `led2.bright` (relative to the tubes), `led2.color`. A colour gives the stripe an effect of its own |
| `stripe_color2` | select, as `led_color2` | colour name | `led2.color2` |
| `stripe_speed` | number, % | `10`-`400` | `led2.speed` |
| `stripe_reverse` | switch: the stripe runs against the direction of the tubes | `ON` / `OFF` | `led2.rev` |
| `led_chime` | switch: a rainbow runs across at every full hour | `ON` / `OFF` | `led.chime` |
| `hw_dimming` | switch, only on the IPSTube Gen1, whose dimming transistor may be missing (elsewhere the topic is emptied) | `ON` / `OFF` | `disp.hwdim` |
| `time_zone` | text | IANA name, e.g. `Europe/Berlin` | `time.tz` |
| `restart` | button | `PRESS` | restarts the clock |
| `firmware` | update: installed / latest version, progress, reason of a failed attempt | `install` | installs the newest release (P5.2) |
| `ip` | sensor (diagnostic) | – | – |
| `storage_free` | sensor (diagnostic, kB): free space for faces | – | – |

The names of the `night_*` entities all start with "Night mode", so Home Assistant, which sorts
by name, shows them together (D-038).

Brightness works like the on-device menu: by day the lights show and set the day levels
(`disp.bright`, `led.bright`), while the night levels apply (night mode on and inside its window)
the night levels (`night.bright`, `night.led`). The backlight effect does the same while
`night.mode` names an effect for the night. The state is sent again when the period changes.

When it connects, the clock subscribes to the topics v1 left retained: the discovery topics of
the v1 entities (`main`, `back`, `use_twelve_hours`, `blank_zero_hours`, `pulse_bpm`,
`breath_bpm`, `rainbow_duration`, and from later v1 versions `tz_auto`, `tz_offset`,
`night_dimming`, `night_start`, `day_start`, `night_screen`, `night_backlight`) and
`elekstubehax/<id>/status`, each with `+` as node id and `#` at the end (v1 cut its topics to 63
characters, so `.../config` could end up as `.../confi`). v2 entities never use these names.
Every one whose node id ends in the clock's own MAC suffix (`-a1b2c3`) gets an empty retained
message, so Home Assistant drops the dead v1 entities of this device, also those v1 published
under an older name of the clock (D-031). Other clocks' topics are never touched.

Commands become a settings patch and go through the same checks as `PATCH /api/config` (an
unknown clock face is refused there); an invalid value is logged and the state is sent again, so
Home Assistant shows the real value. A command gives one state message (the same 0.3 s delay).

Device in Home Assistant (D-029): identifier `<id>` as in v1, name `dev.name` or, as in v1,
`<board model> (<MAC3>)` (e.g. `IPSTube Tube Clock (A1B2C3)`), manufacturer the board vendor,
model the board profile name. Unique ids are `<id>_<entity>`; the entities differ from v1's,
so a clock moved from v1 keeps its device in Home Assistant and gets new entities; the old
ones are removed as described above.
