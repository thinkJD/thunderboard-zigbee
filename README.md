# thunderboard-zigbee

Zigbee 3.0 router firmware for the Silicon Labs Thunderboard Sense (SLTB001A, EFR32MG1P132F256GM48) that exposes all on-board sensors plus an external PIR to Zigbee2MQTT.

Written largely with an AI coding assistant (Claude Code). It works: it runs on my board, joined to Zigbee2MQTT 2.x, with all sensors and the PIR reporting in Home Assistant. The code has not been reviewed in depth, so use it at your own risk.

| Value | Source | Zigbee | Zigbee2MQTT |
|---|---|---|---|
| Temperature, humidity | Si7021 | ep 1, 0x0402 / 0x0405 | `temperature`, `humidity` |
| Pressure | BMP280 | ep 1, 0x0403 | `pressure` |
| Illuminance | Si1133 | ep 1, 0x0400 | `illuminance` |
| eCO2 | CCS811 | ep 1, 0x040D | `co2` |
| Occupancy | PIR on PF5 | ep 1, 0x0406 | `occupancy` |
| TVOC | CCS811 | ep 2, Analog Input | `voc` |
| UV index | Si1133 | ep 3, Analog Input | `uv_index` |
| Sound level | SPV1840 mic | ep 4, Analog Input | `sound_level` |

## Build and flash

```sh
nix develop
make build     # slc generate + zap + compile
make flash     # write via the on-board J-Link (OpenOCD)
make restore   # put the factory BLE demo back (backup/factory-flash.bin)
make monitor   # serial log, 115200 baud
```

Needs `.deps/` (gitignored, ~2.5 GB):

- `gecko_sdk/` — Gecko SDK v4.0.2 (`gecko-sdk.zip` from the GitHub release; last version with EFR32MG1 Zigbee libraries)
- `slc_cli/`, `python/`, `zap/` — from `https://updates.silabs.com/studio/v6/updates/update_site/archives/` (slc-cli 6.0.22, python 3.10.3, zap 2026.06.17, macOS aarch64)
- `home/` — slc/zap state, created on first run; slc needs `slc configuration --sdk` and `slc signature trust --sdk` once

## Board controls

- LED0 (PD12, red on this board) blinks while searching for a network and lights for 5 s once joined; the board retries every 30 s.
- BTN0: short press retries joining, hold 5 s to leave the network.
- LED1 (PD11) mirrors the PIR state.
- The LED next to the USB socket belongs to the on-board J-Link debugger and blinks whenever no USB host is attached (e.g. on a charger); the firmware cannot control it.

## PIR wiring

| PIR | Pad |
|---|---|
| VCC (5 V) | EXP18 `5V` (USB VBUS, only present on USB power) |
| GND | EXP1 |
| OUT | EXP11 (PF5, 5 V tolerant) |

## Zigbee2MQTT

1. Set `advanced.enable_external_js: true` in the Zigbee2MQTT `configuration.yaml` and restart it.
2. Copy `z2m/thunderboard-sense-zb.mjs` to `external_converters/` next to that file (or save it via Settings → Dev console → External converters).
3. Permit join; the board pairs as `thinkJD thunderboard-sense-zb`.

## Notes

- GSDK 4.0.2 has no board definition for BRD4160A; pins come from RIOT OS `boards/sltb001a` and the board user guide UG250. Sensor power domains are switched by the on-board EFM8 controller at I2C 0x48 (wake pin PD10).
- slc forces the SDK's ZCL index, which lacks the Analog Input cluster, so `make generate` reruns zap-cli with `firmware/config/zcl/zcl-zap.json` (adds `analog-input.xml`). The `.zap` file uses the old feature level 67 format because zap 2026 drops endpoints from newer-format files with these templates.
- The factory firmware sleeps too fast for OpenOCD's reset-halt, so `make flash` halts and writes directly, retrying up to 10 times.
- Sensors are sampled every 30 s. Each value is reported at most once a minute and only on a real change (0.2 °C, 1 % RH, 1 hPa, ~10 % light, 50 ppm CO2, 20 ppb TVOC, 0.5 UV, 3 dB), and at least every 30 minutes; occupancy is reported immediately.
- The CCS811 runs in its 10 s mode to keep self-heating down; its 60 s mode never signalled new data on this board.
- Temperature reads a few degrees high on USB because the board heats itself; set `temperature_calibration` in Zigbee2MQTT against a reference thermometer. The CCS811 needs about 20 minutes of warm-up (48 h on first use). Sound level is an uncalibrated estimate from the mic's datasheet sensitivity.
