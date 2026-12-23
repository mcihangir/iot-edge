# Command Manager and peripheral refactor · main c580fbd

Merge this cumulative archive into the original application or the JSON overlay.
Ignore earlier ZIPs. Preserve local changes. Run python tools/migrate_peripherals.py
from the application root to archive recognized obsolete files. The setup and board
checklist are in docs/25_peripherals.md. The MQTT contract is in docs/24_command_manager.md.

For a clean Git c580fbd checkout only, an alternative is to apply the enclosed
command_manager.patch using git apply --check followed by git apply, instead of
copying the overlay. The patch includes source deletions. The original external
USB, HAL and MCUboot patches are unchanged. Do not reapply them.

## Application changes relative to c580fbd

A = added, M = modified, D = removed. The migration also handles the intermediate
include/gpio_led.h header from earlier JSON packages.

```text
M	CMakeLists.txt
M	Kconfig
M	README.md
M	boards/nucleo_h563zi.overlay
M	docs/00_system_architecture.md
M	docs/02_logging.md
M	docs/06_telemetry_manager.md
M	docs/07_mqtt_service.md
M	docs/20_service_isolation.md
M	docs/23_dfu_manager.md
A	docs/24_command_manager.md
A	docs/25_peripherals.md
M	docs/HANDOFF.md
M	docs/README.md
M	docs/assets/README.md
A	docs/assets/command_manager/flow.dot
A	docs/assets/command_manager/flow.svg
A	docs/assets/peripherals/routing.dot
A	docs/assets/peripherals/routing.svg
D	include/app_io.h
A	include/board_demo.h
A	include/command_manager.h
A	include/io.h
A	include/pwm.h
D	include/pwm_led.h
M	prj.conf
A	src/board/board_demo.c
A	src/command/command_manager.c
M	src/main.c
D	src/peripherals/app_io.c
D	src/peripherals/gpio_button.c
D	src/peripherals/gpio_led.c
A	src/peripherals/io.c
A	src/peripherals/pwm.c
D	src/peripherals/pwm_led.c
D	src/peripherals/uart_service.c
M	src/services/mqtt/mqtt_client.c
M	src/telemetry/telemetry_manager.c
A	tests/command/checks.c
A	tests/command/run.py
M	tests/config/host.h
M	tests/mqtt/checks.c
M	tests/mqtt/run.py
M	tests/services/run.py
M	tests/services/startup.c
M	tests/services/workers.c
A	tools/migrate_peripherals.py

```
