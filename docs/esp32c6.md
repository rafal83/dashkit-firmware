# DashKit on ESP32-C6 Dual Native TWAI (Car-Light-Sync hardware)

See [the validation report](esp32c6-validation.md) for compiled sizes,
test results, deliverables and vehicle validation status.

This is standalone DashKit firmware running on the ESP32-C6's two native TWAI v2
controllers (`TWAI0` + `TWAI1`). Car-Light-Sync supplies only the hardware
reference and pinout; none of its web, Wi-Fi, ESP-NOW, audio, lighting, GVRET
or CANServer services are included. No hardware changes are needed.

Sources referenced:

- Upstream DashKit `e4dc743460c2ded5654404b1ac9b198eab022bac`.
- [Car-Light-Sync GPIOs](https://github.com/rafal83/Car-Light-Sync/blob/93dbf75ef9903bd98bc61a7e48f5d1df67c48425/include/config.h),
  [dual TWAI](https://github.com/rafal83/Car-Light-Sync/blob/93dbf75ef9903bd98bc61a7e48f5d1df67c48425/main/can_bus.c),
  and [integrated LED](https://github.com/rafal83/Car-Light-Sync/blob/93dbf75ef9903bd98bc61a7e48f5d1df67c48425/main/status_led.c).
- ESP-IDF submodule `296b6eab9445fd720e71aecab961e2d3fbca9944` (v5.4.4).

## Wiring and bus numbers

| Physical bus | TWAI controller | TX GPIO | RX GPIO | DashPilot bus byte | Bitrate |
| --- | --- | --- | --- | --- | --- |
| CHASSIS | 0 | 7 | 6 | **0** | 500 kbit/s |
| BODY / VEHICLE | 1 | 15 | 14 | **1** | 500 kbit/s |

The upstream `can_interface.h` comment saying "1-based" was inconsistent with
its code. DashKit's existing factory, DBC manifest, control bus and BLE stream
use **0 and 1**, preserved here without translation or a +1 offset.
The two existing CAN transceivers remain necessary and unchanged.

The integrated status LED is a WS2812 on GPIO **8**, GRB, at 10% brightness.
The original DashKit colors are retained. RMT sends only on a color change
request; there is no animation task. `CONFIG_DASHKIT_STATUS_LED_GPIO=-1` disables
it on a board without this LED. GPIO 5 and I2S GPIOs 18/19/20 remain unused.
Green means initialization succeeded, not that CAN traffic has been verified.

## Build profiles

Install and activate the project's pinned ESP-IDF as usual, including both
targets when using `install.sh` / `install.ps1`:

```bash
git submodule update --init --recursive
./esp-idf/install.sh esp32s3,esp32c6
. ./esp-idf/export.sh

# Default: C6 in normal mode (read/write on both CAN buses, vehicle commands enabled).
python tools/build_firmware.py build

# Original DashKit S3 / 16 MiB / dual MCP2518FD, original behavior.
python tools/build_firmware.py --board s3 build

# Optional passive commissioning mode (hardware listen-only, vehicle commands disabled).
python tools/build_firmware.py --board c6 --can-mode listen-only build
```

The helper uses `build/c6-listen-only`, `build/s3` and `build/c6-normal` with
separate sdkconfig files. It refuses to reuse a C6 config with the opposite CAN
mode. `--build-dir` permits another isolated directory, e.g. for another SDK.
Original `idf.py build` and `sdkconfig.defaults` still select the S3 hardware.
Direct C6 equivalent:

```bash
idf.py -B build/c6-normal -DDASHKIT_BOARD=car-light-sync-c6 build
```

All hardware calls use `can_interface_t`; only the selected backend and LED
implementation compile. The MCP2518FD driver/storage remain available on S3.

## Backup, migration and restoration

**Make and verify a full backup before flashing this board.** The layouts and
settings differ from Car-Light-Sync; migration requires USB, not an OTA from that
firmware. Do not erase the flash before backing it up. Place the board in ROM
download mode and use its current port (Windows may assign a different COM port):

```bash
python tools/backup_flash.py --port COM12
```

This reads exactly 4 MiB, checks it against the chip with `verify_flash`, and
only then saves `flash-4MiB.bin`, `backup.json`, `SHA256SUMS` and the esptool log
under `backups/esp32c6-<UTC timestamp>/`. No write or erase command is issued.
A failed attempt leaves no verified backup manifest. These private flash/NVS
files are excluded from Git. Keep a second copy off the board.

The helper leaves the official RAM flasher stub running (`no_reset_stub`). On
the tested C6/Windows connection, returning from that stub to the ROM loader
could break USB enumeration. If USB stops responding, completely remove power
before re-entering download mode; RESET alone did not reliably recover it.
After flashing, power-cycle normally without holding BOOT to start DashKit.

After a **verified** backup, flash the C6 firmware (normal mode by default, or
add `--can-mode listen-only` for passive commissioning):

```bash
python tools/build_firmware.py --board c6 --port COM12 flash
python tools/build_firmware.py --board c6 --port COM12 monitor
```

To restore the saved original image later, first check its SHA256SUMS and use
`python -m esptool --chip esp32c6 --port <PORT> write_flash 0 <backup.bin>`.
That restores the entire original 4 MiB, including its partitions and NVS.

## Listen-only commissioning (optional)

Passing `--can-mode listen-only` sets `TWAI_MODE_LISTEN_ONLY` on **both** controllers and
allocates no TX queues. In this mode the hardware emits no data, ACK or error
frames. In addition:

- `can_manager_send` and the native backend both reject transmission.
- Vehicle controls and automation config commands return the existing BLE ATT
  "request not supported" error; UUIDs and packet formats are unchanged.
- Transmitting automation initializers/timers/tasks are skipped, regardless of
  old NVS settings. The passive five-finger factory reset remains available;
  gesture-bound vehicle actions cannot run.
- Tesla BLE enrollment/provisioning commands are rejected and neither the Tesla
  client nor pairing worker starts, even if a key already exists.
- DashPilot telemetry, DBC decoding, CAN filters, encrypted pairing/bonds,
  ping/reboot/pairing-window controls and BLE OTA continue to work.

Every five seconds serial diagnostics report each bus's `rx`, `tx`, `skipped`,
`missed`, `overrun`, `errors`, `tx_failed`, REC, TEC and state, plus bridge queue
drops and free/minimum heap. Counters are cumulative since driver init.
`tx` counts frames submitted to TWAI, not confirmed wire transmissions.
On an isolated board without a CAN source, `rx=0` is expected and cannot prove
physical RX works.

Commissioning sequence:

1. Verify boot logs show both correct GPIO pairs, **LISTEN_ONLY**, 4 MiB flash,
   and vehicle commands **DISABLED**. No reset loop; both drivers initialize.
2. With no source, verify both controllers stay running and `tx=0`.
3. On a classic-CAN bench with an existing sender and ACK-capable receiver,
   send distinct known frames onto each bus. The listen-only device does not
   supply ACKs. Confirm only the corresponding RX counter increases and TX
   remains zero. Observe RTR/malformed drops rather than fabricated data.
4. Pair DashPilot, subscribe and install filters for bus 0 and bus 1. Check
   arbitration ID, bus byte, length, payload and timestamps. Include bus 1 /
   `0x679` when checking ambient-lighting telemetry. Try a vehicle-control
   write: it must fail and leave `tx=0` on both buses.
5. Load both buses together while streaming BLE; watch missed/overrun/bridge
   drops, heap and resets. Test bond retention, reconnect, OTA interruption,
   successful OTA and rollback using another **C6 listen-only** image.

Steps needing a source/vehicle/phone are physical acceptance tests, separate
from compilation and host tests. Do not claim full CAN or DashPilot validation
from controller initialization or an idle capture alone.

## Compatible features, flash and RAM

The default normal profile retains all existing classic-CAN vehicle controls,
automations, gestures, optional BTHome buttons, Tesla BLE key/client, app channel,
telemetry, filtering, pairing and OTA. Their implementation and protocol remain
DashKit's.

NimBLE keeps six connections, eight bonds, 16 CCCDs, MTU 512, eight GATT client
procedures, NVS bonding and both central/peripheral roles. C6 derives the BLE
controller connection budget from NimBLE; the S3-only `BT_CTRL_BLE_MAX_ACT` is
not applied. Tasks run on the C6's single application CPU; no core-1 task or
PSRAM requirement is introduced. Size optimization (`-Os`) is enabled at 160 MHz.

The C6 table preserves 24 KiB NVS and OTA rollback, with two equal **0x1f0000
(1,984 KiB)** slots ending exactly at 0x400000. OTA's existing image-size and
ESP-IDF chip validation remain in force. Only C6 application images may be used
for OTA; the original upstream S3 manifest/binaries are not C6 releases. No
change or publication to the original OTA feed is part of this port.

Classic-only internal frames shrink each queued entry by 56 bytes: **14 KiB
saved in the 256-entry bridge queue**, plus the DBC cache and BLE batch savings.
The TWAI RX queues hold 128 messages each. RX workers block on the driver;
there are no per-frame heap allocations or SPI polling. Queue drops and error
counters are observable rather than hidden. The safe profile avoids injector
and Tesla session task stacks. Runtime load and RAM headroom still require
measurement with two active buses and DashPilot.

## CAN FD limitations

The [ESP32-C6 TWAI documentation](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32c6/api-reference/peripherals/twai.html)
specifies classic CAN only: standard 11-bit and extended 29-bit IDs, up to
eight data bytes. CAN FD and bit-rate switching are unsupported. FD/BRS send
requests, including FD frames of eight bytes or fewer, are rejected rather
than truncated. RTR frames cannot be represented by DashPilot's existing
data-frame stream and are counted/skipped.

FD traffic is interpreted as errors by TWAI. Hardware listen-only avoids
actively disturbing such a bus, but cannot decode FD traffic or guarantee
complete reception of adjacent classic frames. **Do not enable normal mode
on a bus carrying CAN FD**, because it can emit error frames. No firmware can
replace the missing FD hardware capability. The original MCP2518FD profile
retains its driver and FD frame storage.

## Automated validation

```bash
bash tools/test/run_can_host_test.sh
bash tools/test/run_can_host_test.sh --c6
bash tools/test/run_native_twai_test.sh
```

The latter executes the actual driver against two independent model
controllers with real host RX threads, in listen-only and normal builds.
It covers wiring, bus tagging, payload/extended-ID conversion, malformed/RTR
handling, FD/BRS rejection, zero sends in listen-only, allocation/install
failures, RX shutdown before driver uninstall, restart, bus-off recovery,
manager filtering/queue overflow and the manager-level TX block. Address and
undefined-behavior sanitizers are enabled. These are simulated controller
tests, not physical CAN measurements.

CI builds the S3, C6 listen-only and C6 normal profiles independently using
the pinned SDK, and retains profile-specific binaries/configs.

Create a distributable ZIP locally with
`python tools/package_firmware.py build/c6-normal` (or `build/c6-listen-only`). It contains the USB
factory image, the application-only OTA image, flashing instructions, the
build configuration, hardware/safety metadata and SHA256SUMS. Use only the
application binary for BLE OTA. The factory image also covers partition/NVS
gaps and is intended for the initial USB migration after a verified backup.
