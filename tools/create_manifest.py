#!/usr/bin/env python3
"""Create the FOTA size/CRC manifest that must accompany the release .bin."""
import argparse
import pathlib
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("firmware_bin", type=pathlib.Path)
parser.add_argument("--output", type=pathlib.Path, default=None)
args = parser.parse_args()

binary = args.firmware_bin.read_bytes()
if len(binary) < 8 or len(binary) > 16 * 1024:
    raise SystemExit("Error: firmware image must be between 8 bytes and 16 KiB")
crc = zlib.crc32(binary) & 0xFFFFFFFF
manifest = f"FOTA-MANIFEST-1\nsize={len(binary)}\ncrc32={crc:08X}\n"
out = args.output or args.firmware_bin.with_suffix(".manifest")
out.write_bytes(manifest.encode("ascii"))
print(f"Created: {out}")
print(f"Size   : {len(binary)} bytes")
print(f"CRC-32 : 0x{crc:08X}")
