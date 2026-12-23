# SPDX-License-Identifier: Apache-2.0
"""Run the real dispatcher and LED implementation with host kernel/driver doubles."""
import json
import os
from ctypes.util import find_library
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
root = here.parents[1]
with tempfile.TemporaryDirectory() as tmp:
    for header in "kernel drivers/gpio drivers/pwm logging/log dfu/mcuboot data/json sys/util sys/atomic".split():
        path = Path(tmp, "zephyr", header + ".h")
        path.parent.mkdir(exist_ok=True, parents=True)
        path.touch()
    host = (root / "tests/config/host.h").read_text()
    codec = host[host.index("enum { JSON_TOK_OBJECT_START"):host.index("enum http_transaction_status")]
    Path(tmp, "descriptors.inc").touch()
    Path(tmp, "codec.inc").write_text(codec)
    mqtt = (root / "src/services/mqtt/mqtt_client.c").read_text()
    config = json.loads((root / "config/default_config.json").read_text())["mqtt_client"]
    assert config["publish_topic"] != config["subscribe_topic"]
    with Path(tmp, "payload.inc").open("w") as out:
        print("static const char *command_topic =", json.dumps(config["subscribe_topic"]), ";", file=out)
        print("static const char *telemetry_topic =", json.dumps(config["publish_topic"]), ";", file=out)
        for signature in ("static bool accepts_command(", "static int payload_step("):
            start = mqtt.index(signature)
            print(mqtt[start:mqtt.index("\n}", start) + 2], file=out)
    exe = Path(tmp, "test")
    for flags in ([], ["-DCONFIG_PWM=1"], ["-DCONFIG_PWM=1", "-DCONFIG_BOARD_PWM_RAMP=1"]):
        subprocess.run(["gcc", *flags, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g",
                        "-no-pie", "-fsanitize=address,undefined", "-I", tmp,
                        "-I", root / "include", "-I", root / "src",
                        here / "checks.c", "-l:" + find_library("json-c"), "-o", exe], check=True)
        subprocess.run([exe], timeout=10, check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
