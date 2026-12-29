# EleksTubeHAX2 long-run recorder

Home Assistant add-on for the long-run test (roadmap P5.8). Every few minutes it reads
`/api/status` and `/api/system` of each clock and shows uptime, resets, free heap and WiFi on one
page. It only reads: nothing is changed on the clocks.

## Install

1. Copy this folder **and** `tools/longrun.py` into `addons/elekstube_longrun` on the Home
   Assistant host (Samba share `addons` or `local_apps`).
2. Reload the add-on store and install "EleksTubeHAX2 long-run recorder".
3. Enter the clocks in the configuration, then start the add-on and open its web UI.

```yaml
clocks:
  - elekstube-a1b2c3.local
every_minutes: 5
keep_days: 90
```

`password` is only needed if the clocks have one (`api.pass`); it is the same for all of them.

## Data

In the add-on's configuration folder (Samba share `addon_configs`), one folder per clock:

- `samples.jsonl` – one line per sample, about 0.1 MB per day and clock at 5 minutes; lines older
  than `keep_days` are dropped. `python tools/longrun.py report <folder>` reads it as well.
- `log-<time>.txt` – log of the clock, saved after every reset (with the lines before it, unless
  the power was lost). It can contain the WiFi name.
- `coredump-<time>.bin` – core dump, saved once when a new one appears.

Several resets between two samples count as one; the saved log shows every start.
