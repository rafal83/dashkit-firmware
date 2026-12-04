#!/usr/bin/env python3
"""Build isolated DashKit hardware profiles using an activated ESP-IDF shell."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=("c6", "s3"), default="c6")
    parser.add_argument("--can-mode", choices=("normal", "listen-only"), default="normal")
    parser.add_argument("--port", help="Serial port for flash/monitor")
    parser.add_argument("--build-dir", type=Path, help="Override the isolated build directory")
    parser.add_argument("actions", nargs="*", default=["build"])
    args = parser.parse_args()
    idf_path = os.environ.get("IDF_PATH")
    if not idf_path:
        parser.error("Activate ESP-IDF first (export.sh / export.ps1).")
    if args.board == "s3" and args.can_mode != "normal":
        parser.error("--can-mode listen-only applies to C6 only; S3 uses normal mode.")
    profile = "s3" if args.board == "s3" else f"c6-{args.can_mode}"
    build = args.build_dir.resolve() if args.build_dir else ROOT / "build" / profile
    defaults = [ROOT / ("sdkconfig.defaults.c6" if args.board == "c6" else "sdkconfig.defaults")]
    if args.board == "c6" and args.can_mode == "listen-only":
        defaults.append(ROOT / "sdkconfig.defaults.c6.listen-only")
    elif args.board == "c6" and args.can_mode == "normal":
        defaults.append(ROOT / "sdkconfig.defaults.c6.normal")
    # Refuse to reuse a cache that menuconfig changed to the opposite safety
    # mode. Existing sdkconfig values override defaults, even on reconfigure.
    config = build / "sdkconfig"
    if args.board == "c6" and config.exists():
        listen = "CONFIG_DASHKIT_CAN_LISTEN_ONLY=y" in config.read_text()
        if listen != (args.can_mode == "listen-only"):
            parser.error(f"{config} has a different CAN mode; use a fresh profile directory.")
    command = [sys.executable, str(Path(idf_path) / "tools" / "idf.py"),
               "-B", str(build),
               f"-DDASHKIT_BOARD={'car-light-sync-c6' if args.board == 'c6' else 'dashkit-s3'}",
               f"-DIDF_TARGET={'esp32c6' if args.board == 'c6' else 'esp32s3'}",
               f"-DSDKCONFIG={config.as_posix()}",
               "-DSDKCONFIG_DEFAULTS=" + ";".join(p.as_posix() for p in defaults)]
    if args.port:
        command.extend(["-p", args.port])
    command.extend(args.actions or ["build"])
    print(f"DashKit profile: {profile}", flush=True)
    return subprocess.call(command, cwd=ROOT)


if __name__ == "__main__":
    raise SystemExit(main())
