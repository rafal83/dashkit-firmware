# DashKit Firmware

[![Discord](https://img.shields.io/badge/Discord-Join%20the%20community-5865F2?logo=discord&logoColor=white)](https://discord.gg/naTZgwVqvA)
![Version](https://img.shields.io/badge/version-0.3.2-brightgreen)
![ESP32-C6](https://img.shields.io/badge/ESP32--C6-Dual%20TWAI%20%7C%20ESP--IDF%205.4-E7352C?logo=espressif&logoColor=white)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

Firmware for **DashKit** on **ESP32-C6** with **dual native TWAI controllers** (Car-Light-Sync 4 MiB hardware; original ESP32-S3 / dual MCP2518FD hardware also supported) for Tesla vehicles. DashKit plugs into the car's CAN buses so you can **control the car**, run **automations** on the device, and feed **live vehicle data** to the [DashPilot](https://github.com/softwiredtech/dashpilot) app.

- 🎛️ **[Vehicle controls](#vehicle-controls)**: open the frunk or glovebox, fold the mirrors, preheat the battery and more, from your phone or a gesture on the center screen
- ⚡ **[Automations](#automations)**: behaviours that run on DashKit itself, even with no phone connected
- 📊 **[Live data for DashPilot](#live-data-for-dashpilot)**: real-time CAN data streamed to the app over Bluetooth

## Vehicle controls

DashPilot sends these commands to DashKit, and DashKit turns them into CAN frames on the vehicle bus. You can also bind any of them to a [multi-finger gesture](#automations).

- 🚗 Frunk / trunk
- 🪞 Mirror fold / unfold
- ↩️ Mirror dip on reverse
- 🔌 Charge port open / close
- 🧤 Glovebox
- 🌬️ Rear AC fan
- 🔄 AC swing
- 🔋 Battery preheat

## Automations

> [!TIP]
> Automations run on DashKit itself, so they keep working when the phone isn't connected. Their settings are saved on the device.

- ✋ **Multi-finger gestures**: bind a 3-, 4- or 5-finger tap on the center screen to any [vehicle control](#vehicle-controls).
- 🌧️ **Auto wiper-off**: turns the wipers fully off when they go from OFF to AUTO. Only acts while lane assist is engaged.
- 🏁 **Sport kick-down**: switches the pedal map to Sport while the accelerator is past a set threshold in Drive.
- ❄️ **Keep climate on**: keeps the cabin conditioned for a set time (1–60 min) after the driver leaves the car.

## Live data for DashPilot

- Two classic CAN buses at 500 kbit/s (chassis + vehicle), each on its own native ESP32-C6 TWAI controller (`TWAI0` and `TWAI1` in read/write `TWAI_MODE_NORMAL`; dual MCP2518FD over SPI also supported on the original S3 board).
- Both buses are received in full, in chunks. The firmware's own features act on the messages listed in `dbc/used_messages.txt`; the app gets the messages it asked for (or, if it hasn't asked, the listed ones).
- An on-device DBC signal layer decodes and caches the latest value of every message it tracks. Automations read signals by name rather than by raw bytes.
- Frames are streamed to the phone over an encrypted, bonded BLE link.

## Interior ambient lighting

Vehicle CAN (bus 1) ID **0x679**, `UI_ambientLightingCtrls`, is forwarded
unchanged over the CAN BLE stream. The message is filter-only in
`dbc/used_messages.txt`; the app decodes it. Apps installing a nonempty CAN
filter must include bus 1 / 0x679 alongside their other entries.

The supplied newer Tesla database layout uses zero-based byte offsets:

| Field | Location |
| --- | --- |
| Enable/effect, raw | Byte 0 |
| Red, green, blue | Bytes 1, 2, 3 |
| Brightness, 0-100% | Byte 4, lower seven bits |
| Target sections, raw | Bits 43-48 |

The section mask is `((data[5] >> 3) | (data[6] << 5)) & 0x3f`.
The DBC assumes a nominal eight-byte payload; forwarding preserves the actual
received length and all bytes. RGB forwarding to a Rive dashboard has been
confirmed working on a user's vehicle. Effect subdivisions, section labels,
and compatibility with other vehicle/software variants remain unverified.

## More features

- 🔑 **Tesla BLE key**: DashKit can enroll as a Tesla BLE key, with the car provisioned and paired from DashPilot. It reports presence, lock, sleep, charging and climate state to the app.
- ⬆️ **OTA updates** from DashPilot. If a new image crash-loops, the device rolls back to the previous one.
- 🔒 **Secure pairing**: only an already-paired phone can open a pairing window. Up to 3 phones can be bonded, with one active connection at a time.
- 🧹 **Factory reset**: hold 5 fingers on the center screen to clear all bonds and reboot.
- 🔘 **BTHome buttons** (experimental): use a Shelly BLU button as a physical trigger, e.g. to open the glovebox.

## Using DashKit with DashPilot

1. Plug in DashKit. The LED turns blue while it boots and green when it's ready (red means a CAN or BLE init failure).
2. In DashPilot, scan for and pair with **DashKit**.
3. DashPilot displays live vehicle data. From its settings you can trigger controls, bind gestures, turn automations on or off, and install firmware updates.
4. Optional: add DashKit as a Tesla BLE key from DashPilot. Tap your key card on the console when prompted, then confirm on the touchscreen (the LED turns cyan while it waits).

## Community Projects

Projects people have built on top of DashKit:

- 🕶️ **[Tesla LilyGO Head-Up Display](https://github.com/philoh-dev/tesla-lilygo-head-up-display)**: a head-up display on a LILYGO T-Display-S3 AMOLED that reads live data from DashKit over BLE. It has a compact HUD layout (speed and essentials) and a "road scene" layout with lane markings, turn signals and blind-spot warnings.

> [!NOTE]
> Built something with DashKit? Open a PR to add it here, or share it on [Discord](https://discord.gg/naTZgwVqvA).

## Building

See [docs/esp32c6.md](docs/esp32c6.md) for the complete **ESP32-C6 / 4 MiB / dual native TWAI** port guide, backup procedure, and OTA details.

### Setup (Linux / macOS / Windows)

```bash
git submodule update --init --recursive
./esp-idf/install.sh esp32c6,esp32s3   # Windows PowerShell: .\esp-idf\install.ps1 esp32c6,esp32s3
```

Activate ESP-IDF in your terminal session:

```bash
. ./esp-idf/export.sh                  # Windows PowerShell: .\esp-idf\export.ps1
```

### Build, package & flash (ESP32-C6 dual TWAI)

```bash
# Default: ESP32-C6 in normal read/write mode on both TWAI buses (build/c6-normal)
python tools/build_firmware.py build

# Flash over USB (preserves existing NVS / BLE bonds) and open serial monitor
python tools/build_firmware.py --port COM13 flash monitor

# Package USB factory image (factory.bin) + BLE OTA image (dashkit-firmware.bin)
python tools/package_firmware.py build/c6-normal

# Optional passive listen-only build (vehicle commands & CAN TX disabled)
python tools/build_firmware.py --can-mode listen-only build
```

Press `Ctrl+]` to exit the serial monitor. For BLE OTA updates from DashPilot, always use `dashkit-firmware.bin` (never `factory.bin`).

To build for the original **ESP32-S3** (16 MiB, dual MCP2518FD) hardware instead:

```bash
python tools/build_firmware.py --board s3 build
```

### Configuration

Options under `idf.py menuconfig` → **DashKit**:

| Option | Default (C6) | Description |
|--------|--------------|-------------|
| `CONFIG_DASHKIT_BOARD_CAR_LIGHT_SYNC` | `y` | ESP32-C6 hardware with dual native TWAI controllers (`TWAI0` + `TWAI1`) |
| `CONFIG_DASHKIT_CAN_LISTEN_ONLY` | `n` | C6 listen-only mode (`n` = normal read/write CAN TX + vehicle controls enabled) |
| `CONFIG_DASHKIT_STATUS_LED_GPIO` | `8` | Integrated WS2812 status LED GPIO (`-1` disables) |
| `CONFIG_DASHKIT_TESLA_BLE` | `y` | Tesla BLE vehicle-command client |
| `CONFIG_DASHKIT_BTHOME` | `n` | BTHome / Shelly BLU button listener |
| `CONFIG_DASHKIT_BTHOME_ALLOWED` | `""` | Comma-separated button addresses allowed to trigger controls (from the "BTHome device … seen" log line) |
| `CONFIG_DASHKIT_LISTEN_ONLY` | `n` | Global listen-only build option (disables CAN TX, vehicle controls and automations) |

## Web installer

`web-flasher/` is a static page (Chrome/Edge on desktop, Web Serial) that erases a DashKit over USB and installs the latest published firmware. It reads the same OTA manifest as DashPilot (the default `dashkit/` track), so a new release shows up without redeploying the page.

- Host the folder as-is on any HTTPS origin.
- The release bucket must allow cross-origin `GET`, otherwise browsers can't download the manifest and firmware.
- `bootloader.bin` and `partition-table.bin` are committed copies from `build/`. Copy them again if the bootloader config or `partitions.csv` changes.
- Local test: serve the folder on `localhost` and open `index.html?manifests=<dir>`, with the manifest at `<dir>/dashkit/manifest.json`.

## Project Layout

| Path | Contents |
|------|----------|
| `main/can/` | Native ESP32-C6 dual TWAI driver (`native_twai.c`), S3 MCP251xFD driver, CAN hardware abstraction, CAN manager, app CAN filter, DBC signal layer |
| `main/ble/` | NimBLE GATT server, OTA service, app channel |
| `main/controls/` | Vehicle control commands, battery preheat |
| `main/automation/` | One file per automation, plus the registry |
| `main/tesla/` | Tesla BLE key enrollment and vehicle-command client |
| `main/bthome/` | BTHome button listener |
| `components/tesla-protocol/` | Tesla vehicle-command crypto, session, protobufs |
| `dbc/` | Vehicle DBC and the `used_messages.txt` manifest |
| `docs/` | ESP32-C6 dual-TWAI port guide and validation report |
| `tools/` | Build/packaging/backup scripts (`build_firmware.py`, `package_firmware.py`, `backup_flash.py`), DBC/proto codegen, host tests |
| `web-flasher/` | Browser installer: erases a DashKit over USB and flashes the latest published release |

The DBC tables (`main/can/dbc/dbc_generated.{c,h}`) are generated from `dbc/used_messages.txt` and committed. If `tools/.venv` exists, `idf.py build` regenerates them automatically:

```bash
python3 -m venv tools/.venv && tools/.venv/bin/pip install -r tools/requirements.txt
```

## Hardware

### ESP32-C6 — Dual Native TWAI (Car-Light-Sync, 4 MiB Flash)

| Function | Peripheral | GPIO | Details |
|----------|------------|------|---------|
| **CHASSIS CAN** (bus `0`) | Native `TWAI0` | TX `7` / RX `6` | 500 kbit/s classic CAN, `TWAI_MODE_NORMAL` (read/write + bus-off recovery) |
| **BODY / VEHICLE CAN** (bus `1`) | Native `TWAI1` | TX `15` / RX `14` | 500 kbit/s classic CAN, `TWAI_MODE_NORMAL` (read/write + bus-off recovery) |
| **Status LED** | WS2812 (RMT) | `8` | GRB, 10% brightness (blue = boot, green = ready, cyan = BLE key pairing, red = error) |
| **USB Console / Flash** | USB Serial/JTAG | `12` (D-) / `13` (D+) | Flashing and periodic 5 s CAN/heap diagnostics |

Both CAN buses use the ESP32-C6's two independent on-chip TWAI v2 controllers connected to external 3.3 V CAN transceivers (no SPI bus or external CAN controller required). Flash layout (`partitions.c6.csv`) provides 24 KiB NVS and two symmetric 1,984 KiB (`0x1F0000`) OTA slots with automatic rollback.

<details>
<summary>Original ESP32-S3 hardware (dual MCP2518FD over SPI, 16 MiB Flash)</summary>

| Function | GPIO |
|----------|------|
| SPI MOSI / SCLK / MISO | `11` / `12` / `13` |
| CAN0 CS / INT | `10` / `9` |
| CAN1 CS / INT | `7` / `8` |
| LED Red / Green / Blue | `39` / `40` / `41` |

Both CAN controllers are MCP2518FD with 40 MHz crystals sharing SPI2 at 10 MHz.
</details>

## License

MIT. See [LICENSE](LICENSE).
