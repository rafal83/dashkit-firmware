#!/usr/bin/env python3
"""Package one compiled hardware profile for USB flashing or BLE OTA."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    build = args.build_dir.resolve()
    dest = (args.output or ROOT / "build" / "artifacts" / build.name).resolve()
    if dest.exists():
        parser.error(f"Output already exists: {dest}; choose a fresh destination.")
    flash = json.loads((build / "flasher_args.json").read_text())
    project = json.loads((build / "project_description.json").read_text())
    config = (build / "sdkconfig").read_text()
    config_header = (build / "config" / "sdkconfig.h").read_text()
    sdk_version = re.search(r"Framework \(ESP-IDF\) ([^\s]+)", config_header)
    chip = flash["extra_esptool_args"]["chip"]
    listen = "CONFIG_DASHKIT_CAN_LISTEN_ONLY=y" in config
    dest.mkdir(parents=True)
    for relative in flash["flash_files"].values():
        source = build / relative
        target = dest / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    for name in ("flash_args", "sdkconfig"):
        shutil.copyfile(build / name, dest / name)
    shutil.copyfile(ROOT / "LICENSE", dest / "LICENSE")
    shutil.copyfile(ROOT / "docs" / "esp32c6.md", dest / "esp32c6.md")
    shutil.copyfile(ROOT / "docs" / "esp32c6-validation.md", dest / "esp32c6-validation.md")
    merge = [sys.executable, "-m", "esptool", "--chip", chip, "merge_bin",
             "-o", str(dest / "factory.bin")] + flash["write_flash_args"]
    for offset, relative in flash["flash_files"].items():
        merge += [offset, str(build / relative)]
    subprocess.run(merge, check=True)
    metadata = {"chip": chip, "flash": flash["flash_settings"]["flash_size"],
                "can_mode": "listen-only" if listen else "normal",
                "vehicle_commands_enabled": not listen,
                "version": project.get("project_version"),
                "idf": sdk_version.group(1) if sdk_version else project.get("git_revision"),
                "idf_commit": project.get("git_revision"),
                "ota_image": flash["app"]["file"], "usb_image": "factory.bin",
                "usb_offset": "0x0", "can_fd": chip == "esp32s3",
                "backup_required_before_migration": True}
    # Original DashKit retains FD storage/controller hardware, but its current
    # upstream stream/TX paths are classic CAN; do not advertise FD protocol.
    metadata["can_fd_hardware"] = metadata.pop("can_fd")
    (dest / "firmware.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    (dest / "FLASH.txt").write_text(
        f"DashKit {chip}: {metadata['can_mode']}\n"
        "Verify a complete backup before the first migration.\n"
        f"USB: python -m esptool --chip {chip} --port <PORT> write_flash 0 factory.bin\n"
        f"BLE OTA: use {metadata['ota_image']}, never factory.bin.\n"
        "The CAN bench/vehicle and DashPilot acceptance tests are separate from compilation.\n",
        encoding="utf-8")
    hashes = []
    for path in sorted(dest.rglob("*")):
        if path.is_file():
            hashes.append(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(dest).as_posix()}")
    (dest / "SHA256SUMS").write_text("\n".join(hashes) + "\n", encoding="ascii")
    archive = shutil.make_archive(str(dest), "zip", dest)
    print(f"Packaged {metadata['chip']} {metadata['can_mode']}: {archive}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
