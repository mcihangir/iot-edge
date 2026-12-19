# SPDX-License-Identifier: Apache-2.0
"""Linux socket integration. Exercise whole service translation units with RTOS adapters."""
import os
import subprocess
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parents[1]
with tempfile.TemporaryDirectory() as tmp:
    for header in ("kernel net/socket net/mqtt sys/atomic sys/fdtable sys/util logging/log zbus/zbus "
                   "task_wdt/task_wdt device devicetree").split():
        path = Path(tmp, "zephyr", header + ".h")
        path.parent.mkdir(exist_ok=True, parents=True)
        path.touch()
    for header in ("telemetry_manager app_io pwm_led http_server modem_manager").split():
        Path(tmp, header + ".h").touch()
    for flags in ([], ["-DCONFIG_TASK_WDT=1", "-DCONFIG_APP_CONFIG_RUNTIME=1"]):
        for name in ("tcp", "mqtt", "startup"):
            exe = Path(tmp, name)
            subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                            "-no-pie", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            "-I", tmp, "-I", root / "include", "-I", root / "src", *flags,
                            "-DTEST_" + name.upper(), here / ("startup.c" if name == "startup" else "workers.c"), "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=10, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
