#!/usr/bin/env python3
"""Calculate the reflected IEEE CRC-32 used by the STM32 bootloader."""
import argparse
import pathlib
import zlib

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("firmware_bin", type=pathlib.Path)
a = p.parse_args()
data = a.firmware_bin.read_bytes()
if not data:
    raise SystemExit("Error: firmware file is empty")
crc = zlib.crc32(data) & 0xFFFFFFFF
print(f"Firmware size : {len(data)} bytes")
print(f"CRC-32        : 0x{crc:08X}")
print("Use tools/create_manifest.py to create the release sidecar manifest.")
print("Optionally pin this value in FOTA_EXPECTED_CRC32 in Inc/fota_config.h.")
if len(data) > 16 * 1024:
    raise SystemExit("Error: image exceeds the 16 KiB Sector 2 application limit")
