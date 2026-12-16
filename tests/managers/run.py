# SPDX-License-Identifier: Apache-2.0
"""Compile the application managers against a deterministic host simulator."""
from pathlib import Path
import subprocess
import tempfile
import os

here = Path(__file__).resolve().parent
root = here.parents[1]
with tempfile.TemporaryDirectory() as tmp:
    for header in ("kernel device devicetree logging/log sys/atomic usb/usbh "
                   "modem/backend/uart modem/pipe net/net_if net/net_ip net/dhcpv4 "
                   "net/net_mgmt net/net_event net/dns_resolve net/socket").split():
        path = Path(tmp, "zephyr", header + ".h")
        path.parent.mkdir(exist_ok=True, parents=True)
        path.touch()
    # Exercise the actual client guards without emulating the MQTT or socket stacks.
    with Path(tmp, "guards.inc").open("w") as guards:
        for service, signature in [("mqtt", "static bool session_valid(void)"),
                                   ("tcp", "static int client_check(void)")]:
            code = (root / f"src/services/{service}/{service}_client.c").read_text()
            start = code.index(signature)
            guards.write(code[start:code.index("\n}", start) + 2] + "\n")
    exe = Path(tmp, "checks")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                    "-no-pie", "-fsanitize=address,undefined", "-g",
                    "-I", tmp, "-I", root / "include", "-I", root / "src",
                    here / "checks.c", "-o", exe], check=True)
    subprocess.run([exe], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))

    # Check the same close helper through Linux TCP, independently of the mock.
    code = (root / "src/network/network_manager.c").read_text()
    start = code.index("void network_manager_prepare_tcp_close(")
    Path(tmp, "close.inc").write_text(code[start:code.index("\n}", start) + 2])
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                    "-no-pie", "-fsanitize=address,undefined", "-g",
                    "-I", tmp, here / "close.c", "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=15, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
