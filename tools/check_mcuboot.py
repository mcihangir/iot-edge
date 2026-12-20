# SPDX-License-Identifier: Apache-2.0
"""Read-only layout check for the NUCLEO-H563ZI IoT-Edge Sysbuild profile."""
import argparse
from pathlib import Path
import struct
import sys

import yaml


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_hex(path, start, limit):
    """Read contiguous extended linear address HEX as emitted by this toolchain."""
    data = bytearray()
    base = 0
    ended = False
    for line in path.read_text(encoding="ascii").splitlines():
        require(line.startswith(":") and not ended, f"Invalid record in {path}")
        record = bytes.fromhex(line[1:])
        require(len(record) >= 5 and len(record) == record[0] + 5 and sum(record) % 256 == 0,
                f"Bad length or checksum in {path}")
        address = int.from_bytes(record[1:3], "big")
        kind, body = record[3], record[4:-1]
        if kind == 4 and len(body) == 2:
            base = int.from_bytes(body, "big") << 16
        elif kind == 0:
            require(base + address == start + len(data), f"Unexpected address in {path}")
            data.extend(body)
            require(start + len(data) <= limit, f"Partition overflow in {path}")
        elif kind == 1 and not body:
            ended = True
        elif kind != 5 or len(body) != 4:
            raise ValueError(f"Unsupported record in {path}")
    require(ended and data, f"Missing EOF or data in {path}")
    return data


def check(root):
    domains = yaml.safe_load((root / "domains.yaml").read_text(encoding="utf-8"))
    require(domains["flash_order"] == ["mcuboot", "iot-edge"], "Unexpected flash order")
    boot = root / "mcuboot" / "zephyr"
    app = root / "iot-edge" / "zephyr"
    for folder, flags in [
        (boot, ["BOOT_VALIDATE_SLOT0=y", "BOOT_SWAP_USING_OFFSET=y", "BOOT_SIGNATURE_TYPE_RSA_LEN=2048"]),
        (app, ["BOOTLOADER_MCUBOOT=y", "USE_DT_CODE_PARTITION=y", "ROM_START_OFFSET=0x400"]),
    ]:
        config = (folder / ".config").read_text(encoding="utf-8").splitlines()
        for flag in flags:
            require("CONFIG_" + flag in config, f"Expected CONFIG_{flag} in {folder}")
        runner = folder / "runners.yaml"
        if runner.exists():
            cfg = yaml.safe_load(runner.read_text(encoding="utf-8"))["config"]
            expected = "zephyr.hex" if folder == boot else "zephyr.signed.hex"
            require(Path(cfg["hex_file"]).name == expected, f"Unexpected HEX in {runner}")
        else:
            print(f"Runner check skipped: {runner} missing")
    loader = read_hex(boot / "zephyr.hex", 0x08000000, 0x08010000)
    signed = read_hex(app / "zephyr.signed.hex", 0x08010000, 0x08100000)
    binary = (app / "zephyr.signed.bin").read_bytes()
    require(len(binary) == len(signed), "BIN and HEX lengths differ")
    magic, _, header, protected, size = struct.unpack_from("<IIHHI", signed)
    require(magic == 0x96F3B83D and header == 1024 and size > 8, "Unexpected image header")
    end = header + size + protected
    require(end < len(signed) and signed[:end] == binary[:end], "BIN and HEX payload mismatch")
    for image in (binary, signed):
        tag, length = struct.unpack_from("<HH", image, end)
        require(tag == 0x6907 and end + length == len(image), "Invalid TLV boundary")
    for data, offset, address, length in [(loader, 0, 0x08000000, len(loader)), (signed, header, 0x08010400, size)]:
        reset = struct.unpack_from("<I", data, offset + 4)[0]
        require(reset & 1 and address <= reset < address + length, "Invalid reset vector")
        print(f"Vector 0x{address:08X}, reset 0x{reset:08X}")
    print("PASS: layout and payload consistency only. Signatures and device state are not checked.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    try:
        check(parser.parse_args().build)
    except (OSError, ValueError, TypeError, KeyError, struct.error, yaml.YAMLError) as exc:
        sys.exit(f"FAIL: {exc}")
