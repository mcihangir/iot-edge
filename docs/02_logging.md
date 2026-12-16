# 02 — Logging Management

**Project:** IoT-Edge | **Platform:** STM32 NUCLEO-H563ZI | **RTOS:** Zephyr 4.5.0

## 1. Purpose

Use Zephyr's native logging subsystem instead of `printk()` for application diagnostics. Provide module identification, timestamps, severity filtering and deferred processing while keeping the serial shell available for interactive diagnostics and future configuration management.

## 2. Logging architecture

![Logging architecture](assets/logging/02_logging_architecture.svg)

Application modules and Zephyr subsystems submit messages to the logging core. With deferred logging, messages are buffered and processed later by the logging processing thread in the standard configuration. The shell logging backend forwards messages through the serial shell to the UART. Shell commands share the same serial transport.

## 3. Configuration

### Application Kconfig

Add the following symbol to the application's `Kconfig` (retain the existing Zephyr Kconfig inclusion and other application options):

```kconfig
config APP_LOG_LEVEL
    int "Application log level"
    range 0 4
    default 3
    help
      Sets the logging level for the IoT-Edge application.
      0: Disabled
      1: Error
      2: Warning
      3: Info
      4: Debug
```

### prj.conf

```ini
# Logging subsystem
CONFIG_LOG=y
CONFIG_LOG_MODE_DEFERRED=y
CONFIG_LOG_BACKEND_UART=n

# Zephyr system logging
CONFIG_LOG_DEFAULT_LEVEL=2
CONFIG_KERNEL_LOG_LEVEL_WRN=y

# Application logging
CONFIG_APP_LOG_LEVEL=3

# Zephyr Shell
CONFIG_SHELL=y
CONFIG_SHELL_BACKEND_SERIAL=y
CONFIG_SHELL_LOG_BACKEND=y
CONFIG_NET_SHELL=y
```

Level 3 is the recommended normal development baseline; level 4 enables additional diagnostics. The successful serial test used level 4. The final committed level should be confirmed before committing.

`CONFIG_LOG_DEFAULT_LEVEL` is the fallback level for modules without an explicit level, not a universal system-wide ceiling. Individual Zephyr subsystems may have their own settings. `CONFIG_KERNEL_LOG_LEVEL_WRN` explicitly sets the kernel level. Global maximum-level and runtime/backend filtering settings can further restrict output.

## 4. Log levels

![Log level filtering](assets/logging/02_log_levels.svg)

| Level | Meaning | Macro | Messages included |
|---|---|---|---|
| 0 | Disabled | — | None |
| 1 | Error | `LOG_ERR()` | ERR |
| 2 | Warning | `LOG_WRN()` | ERR, WRN |
| 3 | Information | `LOG_INF()` | ERR, WRN, INF |
| 4 | Debug | `LOG_DBG()` | ERR, WRN, INF, DBG |

DEBUG is the most verbose and least severe level. The module registration level controls which messages are compiled in, subject to global logging configuration. Runtime filtering cannot restore messages excluded at build time.

## 5. Application module integration

Each independent C module includes the logging header and registers a unique module name, normally matching its filename.

```c
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(network_manager, CONFIG_APP_LOG_LEVEL);
```

Example:

```c
LOG_INF("Starting DHCPv4 client");
LOG_DBG("Interface index: %d", iface_index);
LOG_WRN("Network connection lost");
LOG_ERR("Socket creation failed: %d", err);
```

Use printf-style format specifiers matching argument types. Do not append newline characters or redundant module prefixes. Zephyr supplies the timestamp, severity and module name.

For a module spanning multiple C files, use `LOG_MODULE_REGISTER()` in exactly one translation unit and `LOG_MODULE_DECLARE(module_name, CONFIG_APP_LOG_LEVEL)` in the others.

### Current application modules

| Source file | Log module |
|---|---|
| `src/main.c` | `main` |
| `src/network/network_manager.c` | `network_manager` |
| `src/services/tcp/tcp_client.c` | `tcp_client` |
| `src/peripherals/gpio_led.c` | `gpio_led` |
| `src/peripherals/gpio_button.c` | `gpio_button` |
| `src/peripherals/pwm_led.c` | `pwm_led` |
| `src/peripherals/uart_service.c` | `uart_service` |
| `src/sensors/temperature_sensor.c` | `temperature_sensor` |
| `src/config_manager/config_manager.c` | `config_manager` |
| `src/services/http/http_server.c` | `http_server` |
| `src/services/mqtt/mqtt_client.c` | `mqtt_client` |
| `src/telemetry/telemetry_manager.c` | `telemetry_manager` |

In the 6 December source, both `telemetry_manager` and `temperature_sensor` register `LOG_LEVEL_ERR` explicitly instead of `CONFIG_APP_LOG_LEVEL`. Their INFO and DEBUG messages are suppressed; this does not disable sampling, telemetry publication or transport operation.

## 6. Deferred logging

![Deferred logging flow](assets/logging/02_deferred_logging.svg)

In deferred mode, the caller packages a log message for later processing instead of synchronously formatting and transmitting every message. This reduces work in application execution paths, but does not eliminate logging overhead. Buffer memory and UART throughput are finite; excessive logging can cause dropped messages. Immediate mode processes messages in the caller's context and is not the selected baseline.

## 7. Serial shell and duplicate messages

During hardware testing, identical messages with identical timestamps appeared twice, sometimes interleaved. The UART logging backend and serial shell logging backend were likely both writing to the same UART. Selecting the shell logging backend as the sole log output path eliminated duplication in the subsequent observed boot and TCP test.

Keep `CONFIG_LOG_BACKEND_UART=n` and `CONFIG_SHELL_LOG_BACKEND=y` when using this serial shell arrangement. Verify the effective settings in `build/primary/zephyr/.config` if duplication returns. The exact build directory may differ.

## 8. Logging guidelines

- ERROR: failed operations requiring attention.
- WARNING: recoverable failures or abnormal conditions.
- INFO: initialization, network state transitions, connection results and useful telemetry.
- DEBUG: device details, internal state and diagnostic information.
- Avoid logging every successful iteration of periodic threads. Avoid repetitive LED toggle diagnostics; retain error reporting.
- Keep interrupt handlers short; defer nonessential diagnostics to thread context.
- Do not expose credentials, tokens or other secrets in logs.
- Keep logging separate from functional control flow.

## 9. Verification procedure

1. Build and flash the application with `CONFIG_APP_LOG_LEVEL=4`.
2. Open the board's serial terminal (COM16 in the observed setup).
3. Verify timestamps, module names, INFO/DEBUG messages and absence of duplicate messages.
4. Temporarily add the following statements to `main()`:

```c
LOG_ERR("Test ERROR message");
LOG_WRN("Test WARNING message");
LOG_INF("Test INFO message");
LOG_DBG("Test DEBUG message");
```

5. Set `CONFIG_APP_LOG_LEVEL=1`, rebuild and flash. Only the application ERROR test message should appear; boot, shell and independently configured system messages may still appear.
6. Remove the temporary test statements, restore the chosen application level (recommended: 3), rebuild and flash.
7. Verify DHCP, TCP connectivity, sensor reporting and shell commands as appropriate for the selected log level.

### Observed results (earlier logging session)

- Duplicate log output disappeared in the latest serial capture.
- Application DEBUG and INFO messages appeared at level 4 without the earlier kernel DEBUG flood.
- DHCP reached READY at 2.159 s; TCP connected at 2.209 s (50 ms after the connection attempt).
- MCU temperature reporting produced 35.398567 C.
- GPIO, PWM and UART service initialization messages appeared.
- ERROR-only filtering and removal of the periodic LED log remain to be confirmed; physical PWM/button operation is not established by initialization logs alone.

## 10. USB and network logging profile

The 14 December application uses deferred logging, the shell backend, a 4096-byte log buffer, application level 3 and global fallback level 2. Keep USB host, ECM, DHCP and resolver INFO messages. The normal profile removes explicit DBG overrides for the DNS resolver, DNS socket dispatcher, Ethernet L2, IPv4, UDP, connection matching and ECM.

The earlier cable test contained 77 dropped messages. The reduced profile capture contained no dropped-message marker. This is a per-run observation. Preserve transfer errors and timestamps. If diagnosis requires per-packet tracing, bound it to a single session and retain the normal build for timing comparison. See [USB test record](15_usb_validation.md).

## 11. References

- [Zephyr 4.3 logging documentation](https://docs.zephyrproject.org/4.3.0/services/logging/index.html)
- [Zephyr 4.3 shell documentation](https://docs.zephyrproject.org/4.3.0/services/shell/index.html)
