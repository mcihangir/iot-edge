# SPDX-License-Identifier: Apache-2.0
"""Host simulation. Optionally check against Zephyr v4.5.0's mcuboot.h."""
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
root = here.parents[1]
with tempfile.TemporaryDirectory() as tmp:
    for h in ("zephyr/dfu/mcuboot zephyr/sys/byteorder zephyr/types zephyr/storage/flash_map zephyr/sys/atomic "
              "zephyr/sys/reboot zephyr/shell/shell bootutil/bootutil_public").split():
        p = Path(tmp, h + ".h")
        p.parent.mkdir(exist_ok=True, parents=True)
        p.touch()
    flags = []
    if "DFU_MCUBOOT_HEADER" in os.environ:
        Path(tmp, "zephyr/dfu/mcuboot.h").write_bytes(Path(os.environ["DFU_MCUBOOT_HEADER"]).read_bytes())
        flags = ["-DREAL_DFU_HEADER", "-DCONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_OFFSET=1"]
    exe = Path(tmp, "checks")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wformat=2",
                    "-fsanitize=address,undefined", "-no-pie", *flags, "-I", tmp,
                    "-I", root / "include", "-I", root / "src", here / "checks.c",
                    "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=10, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
