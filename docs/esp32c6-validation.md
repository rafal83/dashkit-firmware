# ESP32-C6 dual-TWAI port validation — updated 2026-12-04

## Software results

ESP-IDF **5.4.4**, submodule `296b6eab9445fd720e71aecab961e2d3fbca9944`,
official GCC `esp-14.2.0_20260121`, Windows / Python 3.13.5:

| Profile | Result | Application binary | OTA slot | Static D/IRAM used |
| --- | --- | --- | --- | --- |
| **C6 normal (default)** | PASS | 726,448 bytes (709.4 KiB) | 2,031,616 bytes | 102,694 bytes |
| C6 listen-only (optional) | PASS | 636,800 bytes (621.9 KiB) | 2,031,616 bytes | 97,312 bytes |
| Original S3 / MCP2518FD | PASS | 677,264 bytes (661.4 KiB) | 2,097,152 bytes | not measured here |

All three pinned-SDK builds completed without compiler warnings or errors.
The original S3 and C6 listen-only profiles also compiled with the locally
installed ESP-IDF 5.5.1; the packaged deliverables use **5.4.4**.
Static D/IRAM usage is linker accounting, **not runtime free heap**: driver
queues, BLE buffers and task stacks still allocate memory at runtime.

Completed host checks under Ubuntu / GCC with AddressSanitizer and UBSan on
the driver/filter tests:

- Original DBC, MCP251xFD model and CAN-filter suites: PASS.
- The same suites with C6's eight-byte frame storage: PASS.
- Native dual-TWAI suite, listen-only and normal: PASS.
- CAN-manager suite, listen-only and normal: PASS.
- Native receive workers use real host threads in the model tests.
- Independent controller routing, payloads, extended IDs, RTR/malformed drops,
  FD/BRS rejection, zero sends in listen-only, task/install failures, stop/join,
  restart, bus-off recovery, queue overflow and manager-level TX blocking pass.
- Generated partition binary fits 4 MiB; both OTA slots are equal and the last
  ends at exactly `0x400000`.
- `esptool image_info` identifies the listen-only image as ESP32-C6, with a
  valid image checksum and validation hash.
- The build helper rejects a listen-only build directory requested as normal.
- All packaged file SHA256 values and ZIP contents were verified.
- `git diff --check`: PASS.

Reproduce the commands in [the port guide](esp32c6.md). Build logs and the
local SDK environment reside under the ignored `build/` directory.

## Deliverables

ZIP archives under `build/artifacts/`:

- `dashkit-c6-normal.zip`: default ESP32-C6 dual-TWAI build with read/write CAN TX (`TWAI_MODE_NORMAL`), vehicle controls, automations, gestures and Tesla BLE enabled.
- `dashkit-c6-listen-only.zip`: optional passive commissioning image (`--can-mode listen-only`, no CAN TX / vehicle commands).
- `dashkit-s3.zip`: preserved original ESP32-S3 / dual MCP2518FD hardware target.

Each ZIP includes `factory.bin` for initial USB migration, `dashkit-firmware.bin`
for BLE OTA, individual flash files, `sdkconfig`, `firmware.json`, instructions
and `SHA256SUMS`. The initial `factory.bin` covers NVS gaps: verify a complete
backup before using it on a new board, and use `python tools/build_firmware.py --port <PORT> flash`
(or BLE OTA with `dashkit-firmware.bin`) when preserving existing NVS / BLE bonds.
Never send `factory.bin` through BLE OTA.

## Hardware status: C6 dual-TWAI validated and CAN TX enabled by default (2026-12-04)

Following physical validation of the ESP32-C6 dual-TWAI port on the vehicle,
the default C6 configuration (`sdkconfig.defaults.c6`, `CONFIG_DASHKIT_CAN_LISTEN_ONLY=n`)
now runs both native TWAI controllers (`TWAI0` CHASSIS `TX=GPIO7/RX=GPIO6` and
`TWAI1` BODY/VEHICLE `TX=GPIO15/RX=GPIO14`) in `TWAI_MODE_NORMAL` at 500 kbit/s
with 16-frame TX queues, automatic bus-off recovery, full vehicle controls,
on-device automations, multi-finger gestures, and Tesla BLE key support.

### Initial migration & commissioning record (2026-12-01)

After the changed USB connection and manual download-mode sequence, COM13
provided working access to an ESP32-C6FH4, revision v0.2, embedded 4 MiB flash.
The user has the C6 and two CAN interfaces, without a confirmed external CAN
traffic source connected in this session.

A complete **4,194,304-byte backup** was read and verified against the chip
with `verify_flash`, before any flash write. Files are in the ignored directory
`backups/esp32c6-20261201T093731Z/`: the original image, `backup.json`,
`SHA256SUMS`, esptool log, and a hash-checked local recovery copy.

```text
Original full-flash backup SHA256:
93b4f4f6f92a94e02405d463bfbc9ce237d3fc4dec831f7bf2289ba7055dcc9b
```

The chip's base MAC was checked against the backup identity, and the complete
backup was verified against the chip a second time immediately before flashing.
The C6 **listen-only** factory image was then flashed and its write hash verified.
The normal profile was not flashed. No vehicle command was issued.

After a full power cycle, Windows BLE scanning detected **DashKit**. A real GATT
connection read firmware version **0.3.2** and verified the expected CAN,
OTA and app-channel services (`CADA0000`, `CADA0100`, `CADA0200`) and their
characteristics. The negotiated ATT MTU was **512**, and three additional
version reads at five-second intervals succeeded on the same connection.
Evidence is in `build/c6-ble-scan.json`,
`build/c6-ble-gatt.json` and `build/flash-verified-com13.log`.
The test did not pair/bond the PC or issue vehicle commands.

BLE advertising starts after both CAN interfaces initialize/start in `app_main`;
its successful appearance provides indirect evidence of controller initialization.
It does **not** prove physical RX, the idle error counters, or wire-level TX behavior.

USB remains unreliable during software resets and JTAG access. The serial
captures were empty or failed, so runtime CAN counters and heap could not be
read. A JTAG probe was stopped after USB errors. For this board/host combination,
exiting the flasher stub back to ROM can lose USB access; the backup tool now
uses `--after no_reset_stub`, and the successful flash sequence kept one
connection between backup verification and writing. A full power cycle restored
normal startup. Firmware BLE operation was independently confirmed.

Remaining physical acceptance tests:

1. Establish reliable console access and check both controller states, LED,
   runtime heap, idle errors and zero TX counters.
2. With a classic-CAN source, validate RX independently and concurrently on
   both buses, then DashPilot pairing, telemetry, filters and command rejection.
3. Exercise BLE OTA, interruption and rollback using C6 listen-only images.

The initial BLE checks are not a full DashPilot application test or an endurance
test. CPU load and runtime RAM remain unmeasured; no actual CAN frame reception
or hardware zero-transmission measurement has been demonstrated yet.
