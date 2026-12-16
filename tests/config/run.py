# SPDX-License-Identifier: Apache-2.0
"""Exercise actual application configuration paths with a Linux host adapter."""
from pathlib import Path
from ctypes.util import find_library
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
root = here.parents[1]
lib = find_library("json-c")
if not lib:
    raise SystemExit("Linux host test requires libjson-c")


def fragment(file, begin, end):
    text = (root / file).read_text()
    return text[text.index(begin):text.index(end, text.index(begin))]


with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    for name in "zephyr/kernel zephyr/logging/log zephyr/sys/util zephyr/data/json zephyr/shell/shell network_manager modem_manager".split():
        header = tmp / (name + ".h")
        header.parent.mkdir(exist_ok=True, parents=True)
        header.touch()
    raw = (root / "config/default_config.json").read_bytes()
    (tmp / "default_config.inc").write_text(",".join(map(str, raw)) + ",")
    schema = "src/json_schema.c"
    (tmp / "descriptors.inc").write_text(
        fragment(schema, "static const struct json_obj_descr desc_json_interface", "/* ===") +
        fragment(schema, "const struct json_schema schema_config_network", "/* ==="))
    http = (root / "src/services/http/http_server.c").read_text()
    start = http.index("struct http_config_resource {")
    end = http.index("\n}", http.index("static int http_config_put_handler(", start))
    (tmp / "http.inc").write_text(http[start:end+2])
    (tmp / "shell.inc").write_text(fragment("src/shell/shell_config.c",
        "static int cmd_config_show", "SHELL_STATIC_SUBCMD_SET_CREATE"))
    exe = tmp / "config"
    subprocess.run(["gcc", "-std=gnu11", "-g", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-no-pie",
                    "-I", tmp, "-I", root / "include", "-I", root / "src/config_manager",
                    here / "checks.c", "-l:" + lib, "-o", exe], check=True)
    subprocess.run([exe], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
