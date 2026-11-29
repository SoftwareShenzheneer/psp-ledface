# Interfacing with the GATT server

This document describes how to talk to the `psp-ledface` device over Bluetooth
Low Energy. The firmware runs a NimBLE **GATT server** (peripheral) that exposes
the LED settings; your app is the **GATT client** (central) that discovers,
reads, writes, and subscribes to it.

> Terminology note: the ESP32 is the *server*, your companion app is the
> *client*. This is the reverse of what "connect to a service" often suggests.

Implementation lives in `main/services/gatt/gatt.c`. The service is stateless on
the air — every read returns a snapshot of the live settings, and every write is
applied and persisted immediately.

## Discovery

The device advertises **indefinitely** as general-discoverable, connectable
undirected, with BR/EDR marked unsupported. It re-advertises automatically on a
failed connect and on every disconnect, so it is always discoverable unless
actively connected.

| Field | Value |
|---|---|
| Device name | `psp-ledface` |
| Advertising flags | `LE General Discoverable` + `BR/EDR Not Supported` |
| Connectable | Yes (undirected) |
| Bonding / encryption | None — open, no pairing required |

There is no scan-response payload beyond the name and flags, and no service
UUID in the advertising data. Discover the service after connecting (or by
service discovery in your GATT tool).

## Service and characteristics

One 128-bit custom service holds four characteristics. All four have identical
properties: **read / write / notify** (no indications, no write-without-response,
no signed writes).

Service UUID: `9a7c2e10-4b1f-4c6a-9f2e-3d7b8a0e2c00`

The characteristic UUIDs are 16-bit; most tools display them expanded with the
Bluetooth base UUID:

```
0xA001  ->  0000A001-0000-1000-8000-00805F9B34FB
0xA002  ->  0000A002-0000-1000-8000-00805F9B34FB
0xA003  ->  0000A003-0000-1000-8000-00805F9B34FB
0xA004  ->  0000A004-0000-1000-8000-00805F9B34FB
```

| Characteristic | UUID | Read / write / notify | Value encoding |
|---|---|---|---|
| Power | `0xA001` | R/W/N | 1 byte — `0` = off, `1` = on |
| Color | `0xA002` | R/W/N | 3 bytes — R, G, B, each `0..255` |
| Brightness | `0xA003` | R/W/N | 1 byte — `0..31` |
| Effect | `0xA004` | R/W/N | 1 byte — enum, see below |

### Effect values

`0xA004` holds a single byte selecting the renderer:

| Value | Effect | Uses color? |
|---|---|---|
| `0` | Off (clears strip) | no |
| `1` | Solid | yes |
| `2` | Rainbow (animated) | no |
| `3` | Breathing (sine, ~3 s period) | yes |
| `4` | Pulse (500 ms on / 500 ms off) | yes |

Any value `>= 5` is not a valid effect; the firmware silently coerces it to
`1` (solid) rather than rejecting the write.

### Encoding gotchas

- **Color order is RGB on the air.** The Color characteristic sends bytes in
  R, G, B order, matching `ledfx_settings_t { r, g, b }`. This is independent of
  the *strip wire order*, which is BGR for HD107S — the firmware handles that
  translation internally, so you always use RGB over GATT.
- **Brightness is 0–31, not 0–255.** It maps directly to the APA102/SK9822
  5-bit global brightness register. Values above 31 are clamped to 31.
- **Write lengths are strict.** Power, Brightness, and Effect require exactly
  one byte; Color requires exactly three. A wrong length returns ATT error
  `0x0D` (`Invalid Attribute Value Length`).
- **The service UUID is stored little-endian** in `gatt.c` (NimBLE convention);
  the on-the-air UUID is the string shown above.

## Reading

A read returns the current live settings, taken under the ledfx mutex
(`gatt_access` → `ledfx_get_settings`). There is no caching to worry about:
every read reflects the latest write.

Expected initial values on first boot:

| Characteristic | First-boot value |
|---|---|
| Power | `01` |
| Color | `FF FF FF` |
| Brightness | `1F` (31) |
| Effect | `02` (rainbow) |

After any write these change, and they persist across power cycles in NVS.

## Writing

A write is applied immediately (visible on the strip at the next 20 ms render
tick) and persisted to NVS. Because all four characteristics carry `notify`,
a successful write also pushes an update to any subscribed peer via
`ble_gatts_chr_updated`.

Examples (write with response):

```
Power on:        write 01        to 0000A001-...
Set orange:      write FF 80 00  to 0000A002-...
Dim to 15:       write 0F        to 0000A003-...
Rainbow:         write 02        to 0000A004-...
```

Power and Effect are independent:
- `power = 0` and `effect = 0` both clear the strip, but are stored separately
  and restored independently.
- Set `effect = 0` (off) rather than powering off if you want to keep the master
  power state unchanged while blanking the strip.

## Notifications

Each characteristic exposes the standard CCCD
(Client Characteristic Configuration Descriptor, `0x2902`). To be notified of
changes:

1. Connect.
2. Enable notifications on the characteristic(s) you care about by writing
   `01 00` (notifications enabled) to its `0x2902` descriptor.
3. The device then sends a notification on every write to that characteristic.

The notification payload is byte-for-byte identical to the read value. Use
`01 00` — the server does not implement indications, so writing `02 00`
(indications enabled) will not deliver anything.

You only need to subscribe if you want *other* writers' changes to propagate to
you (e.g. a second app, or a future physical control). If your app is the only
writer, read-after-write is sufficient.

## Worked example: nRF Connect

1. Scan → find `psp-ledface`.
2. Connect → tap **Unknown Service** → expand
   `9a7c2e10-4b1f-4c6a-9f2e-3d7b8a0e2c00`.
3. Tap **Unknown Characteristic** `A001` (up-arrow = read, down-arrow = write).
4. Write `01` to `A001` to power on; write `FF0000` (UTF-8/text mode off) to
   `A002` for red.
5. Tap the **notify** button (the ⬇ with a line) on any characteristic to
   subscribe to updates.

## Worked example: Python (bleak)

```python
import asyncio
from bleak import BleakScanner, BleakClient

SERVICE = "9a7c2e10-4b1f-4c6a-9f2e-3d7b8a0e2c00"
POWER       = "0000a001-0000-1000-8000-00805f9b34fb"
COLOR       = "0000a002-0000-1000-8000-00805f9b34fb"
BRIGHTNESS  = "0000a003-0000-1000-8000-00805f9b34fb"
EFFECT      = "0000a004-0000-1000-8000-00805f9b34fb"

def on_notify(sender, data):
    print(f"notify {sender}: {data.hex(' ')}")

async def main():
    device = await BleakScanner.find_device_by_name("psp-ledface", timeout=10)
    if device is None:
        print("psp-ledface not found")
        return

    async with BleakClient(device) as client:
        # Read current state
        power = (await client.read_gatt_char(POWER))[0]
        r, g, b = await client.read_gatt_char(COLOR)
        bright = (await client.read_gatt_char(BRIGHTNESS))[0]
        effect = (await client.read_gatt_char(EFFECT))[0]
        print(f"power={power} color=#{r:02x}{g:02x}{b:02x} "
              f"brightness={bright} effect={effect}")

        # Write: power on, teal, brightness 20, breathing
        await client.write_gatt_char(POWER, bytes([1]), response=True)
        await client.write_gatt_char(COLOR, bytes([0, 255, 255]), response=True)
        await client.write_gatt_char(BRIGHTNESS, bytes([20]), response=True)
        await client.write_gatt_char(EFFECT, bytes([3]), response=True)

        # Subscribe to changes (e.g. from another app)
        await client.start_notify(COLOR, on_notify)
        await asyncio.sleep(60)  # observe notifications
        await client.stop_notify(COLOR)

asyncio.run(main())
```

## Notes for other clients

- **Default MTU is 23** (the firmware does not negotiate a larger one). All
  payloads here are ≤ 3 bytes, so this is irrelevant in practice, but don't
  assume large writes will fit.
- **No security:** there is no bonding, pairing, or encryption. Anyone in range
  can read and write. Keep this in mind for public deployments.
- **Address type** is auto-inferred (`ble_hs_id_infer_auto`); use whatever
  address the scan reports and don't assume it's a public address.
