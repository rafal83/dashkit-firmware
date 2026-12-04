#!/usr/bin/env python3
"""Read and verify a complete 4 MiB ESP32-C6 flash backup before migration.

No erase/write commands are used. The existing firmware is left in the
bootloader; backup files contain private NVS data and are ignored by Git.
"""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import re
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FLASH_SIZE = 4 * 1024 * 1024


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", default="460800")
    args = parser.parse_args()
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    dest = ROOT / "backups" / f"esp32c6-{stamp}"
    dest.mkdir(parents=True, exist_ok=False)
    partial = dest / "flash-4MiB.partial"
    log = dest / "esptool.log"
    command = [sys.executable, "-m", "esptool", "--chip", "esp32c6",
               "--port", args.port, "--baud", args.baud,
               "--before", "no_reset", "--after", "no_reset_stub"]
    try:
        with log.open("w", encoding="utf-8") as output:
            identified = subprocess.run(command + ["flash_id"], text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=True)
            output.write(identified.stdout)
            output.flush()
            detected = re.search(r"Detected flash size:\s*(\d+)MB", identified.stdout)
            if not detected or int(detected.group(1)) != 4:
                raise RuntimeError("Expected a 4 MiB chip; refusing to label a partial backup as complete")
            print(f"Reading full flash to {partial}", flush=True)
            subprocess.run(command + ["read_flash", "0", hex(FLASH_SIZE), str(partial)],
                           stdout=output, stderr=subprocess.STDOUT, check=True)
            if partial.stat().st_size != FLASH_SIZE:
                raise RuntimeError("Incomplete flash read; backup is NOT verified")
            print("Verifying backup against the chip (read only)...", flush=True)
            subprocess.run(command + ["verify_flash", "0", str(partial)],
                           stdout=output, stderr=subprocess.STDOUT, check=True)
    except (subprocess.CalledProcessError, RuntimeError) as error:
        if isinstance(error, subprocess.CalledProcessError) and error.stdout:
            with log.open("a", encoding="utf-8") as output:
                output.write(error.stdout)
        print(log.read_text(encoding="utf-8", errors="replace")[-4000:], file=sys.stderr)
        print(f"Backup failed: {error}. No flash write performed.", file=sys.stderr)
        return 1
    backup = partial.with_suffix(".bin")
    partial.rename(backup)
    digest = hashlib.sha256(backup.read_bytes()).hexdigest()
    metadata = {"chip": "esp32c6", "port": args.port, "bytes": FLASH_SIZE,
                "file": backup.name, "sha256": digest,
                "verified_against_chip": True,
                "created_utc": datetime.now(timezone.utc).isoformat()}
    # C6 reports an EUI-64 as MAC as well as a six-byte BASE MAC.
    mac = re.search(r"BASE MAC:\s*([0-9a-fA-F:]+)", log.read_text(encoding="utf-8", errors="replace"))
    if mac:
        metadata["mac"] = mac.group(1)
    (dest / "backup.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    (dest / "SHA256SUMS").write_text(f"{digest}  {backup.name}\n", encoding="ascii")
    print(f"VERIFIED BACKUP: {backup}\nSHA256: {digest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
