# SPDX-License-Identifier: Apache-2.0
"""Exercise the application poll loop and event callback on a Linux host."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
root = here.parents[1]
source = (root / "src/services/mqtt/mqtt_client.c").read_text()
config = json.loads((root / "config/default_config.json").read_text())["mqtt_client"]
assert (config["host"], config["port"]) == ("broker.hivemq.com", 1883)
with tempfile.TemporaryDirectory() as tmp:
    with Path(tmp, "mqtt.inc").open("w") as out:
        for line in source.splitlines():
            if line.startswith("#define MQTT_"):
                print(line, file=out)
        print(source[source.index("static size_t payload_left;"):source.index("static bool session_valid(")], file=out)
        for sig in ("static int payload_step(", "static void mqtt_event_handler(",
 "static void client_prepare(", "static int client_process(",
                    "static int publish_replies(", "static int client_connect(", "static void client_abort("):
            i = source.index(sig)
            print(source[i:source.index("\n}", i) + 2], file=out)
    exe = Path(tmp, "mqtt")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g",
                    "-no-pie", "-fsanitize=address,undefined", "-I", tmp, "-I", root / "include",
                    here / "checks.c", "-o", exe], check=True)
    subprocess.run([exe], env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"), check=True)
