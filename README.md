# psp-ledface

Addressable-LED party piece for a PSP. An ESP32-S3 drives a daisy-chained strip
of **HD107S** LEDs (APA102/SK9822-family: clock + data, *not* WS2812) and
exposes them over **BLE GATT**, so a companion app can change color, brightness,
and effects. Settings persist in NVS across power cycles.

## Current state

- APA102/SK9822/HD107S SPI driver (`main/services/apa102`)
- Effects engine + NVS persistence (`main/services/ledfx`): off / solid / rainbow /
  breathing / pulse
- NimBLE GATT server (`main/services/gatt`): power, color, brightness, effect
- Rainbow is the default effect on first boot

## Hardware

| Part | Notes |
|---|---|
| MCU | Seeed Studio XIAO ESP32S3 (ESP32-S3R8: 8 MB flash + 8 MB octal PSRAM) |
| LEDs | HD107S (APA102/SK9822 protocol, **BGR** wire order) |
| Onboard LED | Yellow, GPIO21, active-low (heartbeat) |

### Wiring (defaults — change in `idf.py menuconfig`)

| Strip pin | XIAO pad | GPIO | Config option |
|---|---|---|---|
| `CI` (clock) | `D8` | GPIO7 | `APA102_CLK_GPIO` |
| `DI` (data) | `D10` | GPIO9 | `APA102_DATA_GPIO` |
| `VCC` | 5 V (separate) | — | — |
| `GND` | `GND` | — | — |

- **Common ground** is mandatory. Power the strip from 5 V, not the 3V3 rail.
- If red/blue look swapped, flip `APA102_COLOR_ORDER` to RGB (HD107S should be
  BGR, so leave it unless your strip disagrees).

## Toolchain

This repo targets **ESP-IDF v6.1** (installed side-by-side with v5.5):

```bash
source ~/esp/activate-v6.1.sh
```

## Build, flash, monitor

```bash
source ~/esp/activate-v6.1.sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor   # XIAO's native USB-C
```

If auto-reset doesn't enter download mode: hold **BOOT**, tap **RESET**, release
**BOOT**, then flash.

## BLE GATT service

- **Device name:** `psp-ledface`
- **Service UUID:** `9a7c2e10-4b1f-4c6a-9f2e-3d7b8a0e2c00`

| Characteristic | UUID | Type | Value |
|---|---|---|---|
| Power | `0xA001` | read/write/notify | 1 byte: 0 = off, 1 = on |
| Color | `0xA002` | read/write/notify | 3 bytes: R, G, B (0–255 each) |
| Brightness | `0xA003` | read/write/notify | 1 byte: 0–31 |
| Effect | `0xA004` | read/write/notify | 1 byte: 0=off 1=solid 2=rainbow 3=breathing 4=pulse |

The 16-bit characteristic UUIDs show as `0000XXXX-0000-1000-8000-00805F9B34FB`
in nRF Connect and similar tools. Writes take effect immediately and persist to
NVS.

Full client-side reference (discovery, read/write/notify semantics, encoding
gotchas, and worked examples for nRF Connect and Python/bleak) lives in
[`docs/gatt-interface.md`](docs/gatt-interface.md) (also as a styled
[HTML page](docs/gatt-interface.html)).

## Layout

```
main/main.c                 boot: NVS → apa102 → ledfx → gatt (+ heartbeat)
main/services/apa102/       APA102/SK9822/HD107S SPI driver (apa102.c/h)
main/services/ledfx/        settings struct, effects task, NVS persistence
main/services/gatt/         NimBLE GATT server (characteristics above)
main/Kconfig.projbuild      LED count/pins/clock-speed/color-order
sdkconfig.defaults          XIAO S3R8 flash + octal PSRAM + USB console + NimBLE
```

The code lives in a single `main` component, with each service as a flat
`.c`/`.h` pair under `main/services/`, mirroring the `actuator-driver` layout.

## Roadmap

1. ~~Blinky + APA102 driver~~
2. ~~BLE GATT + effects + NVS persistence~~ (this)
3. Companion app (or generic GATT tool) to drive it
4. PSP power integration: a rail live when on **or** charging powers the XIAO
   and the strip; distinguish on-vs-charging for a "breathing while charging"
   mode. Factory-reset-via-GATT is a candidate follow-up (`ledfx_reset_settings`
   hook already exists).

## References

- [Seeed XIAO ESP32S3 pinout](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/)
- [ESP-IDF v6.0 peripherals migration guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/migration-guides/release-6.x/6.0/peripherals.html)
- [HD107S datasheet](https://www.rose-lighting.com/wp-content/uploads/sites/53/2019/09/HD107S-Specificaion-V1.0.1-rose-lighting.pdf)
