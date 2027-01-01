# Notice and attribution

EleksTubeHAX2 is a rewrite of the custom firmware **EleksTubeHAX** (v1) on plain ESP-IDF.
It contains no v1 source code, but builds directly on the hardware knowledge, reverse engineering
and design work collected in v1. This project would not exist without the people below.

Copyright (C) 2026 Clemens Sutor (Martinius79) and the EleksTubeHAX2 contributors.

## Licence

EleksTubeHAX2 is free software, licensed under the **GNU General Public License v3.0 or later**
(SPDX: `GPL-3.0-or-later`), the same licence family as v1. See [LICENSE](LICENSE).
Source files carry an `SPDX-License-Identifier` header.

## Origin projects

- **EleksTubeHAX** by Mark Smith (**@SmittyHalibut**) – the original hack of the EleksTube IPS
  clock and the first open firmware.
- **EleksTubeHAX** continued by Aljaž Ogrin (**@aly-fly**) – https://github.com/aly-fly/EleksTubeHAX –
  support for many clone clocks, maintenance and releases.
- Clemens Sutor (**@Martinius79**) – v1 co-maintainer, board support for most clones, author of v2.

## v1 contributors

Code, fixes, board support or hardware findings in v1 (from the v1 git history and README):

- @icebreaker-ch, @meddle99, @OggyP, @bitrot-alpha – code snippets and features
- @victorvuelma, @gamba69 (Igor K. Dulevich) – Home Assistant support
- @Hans99 – MarvelTubes Mini integration
- @Fastdruid – PunkCyber flashing workaround
- Xander X, Frank Cohen, @Frank-Bemelman, Logan Kennelly, @darkgrue, @MrEcosse (Beyond the Veg),
  @cschwinne, @ExplodingLemur, Pauldy, Spardz, matthewclaude

If you contributed to v1 and are missing here, please open an issue or pull request.

## Third-party components

ESP-IDF and components from the Espressif Component Registry are used under their own licences
(mostly Apache-2.0). Third-party components added later are listed here with name, licence and
source.

| Component | Licence | Source |
|-----------|---------|--------|
| ESP-IDF | Apache-2.0 | https://github.com/espressif/esp-idf |
| espressif/led_strip 3.1.1 (component registry) | Apache-2.0 | https://components.espressif.com/components/espressif/led_strip |
| joltwallet/littlefs 1.23.3 (component registry) | MIT | https://github.com/joltwallet/esp_littlefs |
| espressif/cjson 1.7.19 (component registry, wraps cJSON by Dave Gamble) | MIT | https://components.espressif.com/components/espressif/cjson |
| espressif/mqtt 1.1 (component registry, esp-mqtt) | Apache-2.0 | https://components.espressif.com/components/espressif/mqtt |
| espressif/mdns 1.15.1 (component registry) | Apache-2.0 | https://components.espressif.com/components/espressif/mdns |
| Preact 11 (web UI, bundled into the firmware) | MIT | https://github.com/preactjs/preact |
| pako 2 (deflate part, web UI face encoder, bundled into the firmware) | MIT and Zlib | https://github.com/nodeca/pako |
| ESP Web Tools 10.5 (web installer page on GitHub Pages, `flasher/`; includes esptool-js) | Apache-2.0 | https://github.com/esphome/esp-web-tools |
| esptool-js 0.8 (backup and restore on the web installer page) | Apache-2.0 | https://github.com/espressif/esptool-js |
| Vite, @preact/preset-vite, vite-plugin-singlefile, TypeScript (web UI build tools only) | MIT / MIT / MIT / Apache-2.0 | https://vite.dev, https://github.com/preactjs/preset-vite, https://github.com/richardtallent/vite-plugin-singlefile, https://www.typescriptlang.org |
| littlefs (bundled in joltwallet/littlefs) | BSD-3-Clause | https://github.com/littlefs-project/littlefs |
| littlefs-python (build tool only, not part of the firmware) | BSD-3-Clause | https://github.com/jrast/littlefs-python |
| esp-idf-nvs-partition-gen (build tool only, makes the board NVS images of the web installer) | Apache-2.0 | https://github.com/espressif/esp-idf-nvs-partition-gen |
| pyserial (build tool only, not part of the firmware) | BSD-3-Clause | https://github.com/pyserial/pyserial |
| IANA tz database (generated `components/timekeeping/tz_table.c`, via the `tzdata` Python package) | public domain | https://www.iana.org/time-zones |
| miniz 1.14 `tinfl` (host tests only, `components/etf/third_party`) | Unlicense (public domain) | https://github.com/richgel999/miniz |

## Clock-face graphics

v1 clock faces are not included: their origin is undocumented (D-018). Built-in faces are
rendered by `tools/facegen` from geometry only and are original works of this project. The
generated images are released under **CC0-1.0** (D-019); the generator code is GPL-3.0-or-later.
