# 04 — Shell Interface

See [Wi-Fi, MQTT and FTP credentials](19_credentials.md) for the current v1 schema, shell examples, masked partial updates and verification scope.

Use `config get network cellular.apn`, `config get network`, `config get network wifi.enabled` and `config set network wifi.enabled true`. See [network policy](14_network_config.md). Older command listings below show earlier versions.


**Project:** IoT-Edge · Zephyr v4.5.0 (includes earlier v4.3.0 examples)  
**Status:** Completed baseline; SHOW, generic GET and SET hardware tested.

## 1. Purpose

Provide a lightweight local diagnostic and configuration interface over the existing UART shell. Change runtime parameters without rebuilding or flashing firmware. The application adds commands to Zephyr's existing shell; it does not implement a separate shell or thread.

![Shell architecture](assets/shell_interface/architecture.svg)

## 2. Optional build integration

```kconfig
config APP_CONFIG_SHELL
    bool "Enable application configuration shell"
    depends on APP_CONFIG_MANAGER
    depends on SHELL
    default n
    help
      Enable shell commands for viewing and modifying
      application runtime configuration.
```

```ini
CONFIG_APP_CONFIG_SHELL=y
```

```cmake
target_sources_ifdef(CONFIG_APP_CONFIG_SHELL
    app PRIVATE src/shell/shell_config.c
)
```

Kconfig defines the feature and its dependencies; prj.conf enables it; CMake conditionally compiles the source. `CONFIG_SHELL` enables the OS shell itself. Disabling only the application symbol leaves existing Zephyr commands available. No application `#ifdef` is needed because the entire source file is conditional.

## 3. Registering a root command

`src/shell/shell_config.c`:

```c
/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file shell_config.c
 * @brief Shell interface for application configuration management.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */
#include <zephyr/shell/shell.h>

/**
 * @brief Handle the application configuration shell command.
 * @param shell Pointer to the shell instance.
 * @param argc Number of command arguments.
 * @param argv Array of command arguments.
 * @return 0 on success.
 */
static int cmd_config(const struct shell *shell, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    shell_print(shell, "Configuration Manager Shell");
    return 0;
}

SHELL_CMD_REGISTER(config,
                   NULL,
                   "Application configuration management",
                   cmd_config);
```

| Macro argument | Meaning |
|---|---|
| config | Root command name |
| NULL | No subcommand set yet |
| Help string | Description displayed by help |
| cmd_config | Handler function |

Registration is static at build time; no explicit registration call in main is required. Zephyr dispatches the command from its shell context.

## 4. Handler signature

```c
static int cmd_config(const struct shell *shell, size_t argc, char **argv)
```

| Element | Meaning |
|---|---|
| static | Function has internal linkage within this C file |
| int | Return status; zero success, negative errno for failure |
| const struct shell *shell | Shell instance used for output; do not modify the instance directly |
| size_t argc | Number of arguments passed to this handler |
| char **argv | Array of pointers to argument strings |

For a root handler receiving `config set tcp_client port 8080` directly, `argc` is 5 and the argument layout is:

| Index | String |
|---:|---|
| 0 | config |
| 1 | set |
| 2 | tcp_client |
| 3 | port |
| 4 | 8080 |

With registered subcommands, the invoked handler receives arguments relative to its command, not necessarily the root. Always check argc before indexing argv. `ARG_UNUSED` suppresses unused-parameter warnings during the initial test.

Use `shell_print()` for normal responses and `shell_error()` for errors. These target the invoking shell instance, unlike general application logging.

## 5. Final command hierarchy

![Command tree](assets/shell_interface/command_tree.svg)

```c
SHELL_STATIC_SUBCMD_SET_CREATE(config_subcommands,
    SHELL_CMD_ARG(show, NULL, "Display runtime configuration", cmd_config_show, 1, 0),
    SHELL_CMD_ARG(get, NULL, "Read runtime configuration: <service> <parameter>", cmd_config_get, 3, 0),
    SHELL_CMD_ARG(set, NULL, "Modify runtime configuration: <service> <parameter> <value>", cmd_config_set, 4, 0),
    SHELL_SUBCMD_SET_END
);
SHELL_CMD_REGISTER(config, &config_subcommands,
                   "Application configuration management", NULL);
```

The root displays help. GET receives three arguments including `get`; SET receives four including `set`.

## 6. Generic parameter handling

The old `config_param_descr.h` and `config_param_tables.h` metadata are superseded by the central native JSON descriptors. Shell `config get <service> <field>` and `config set <service> <field> <value>` delegate to `config_get_field()` and `config_set_field()`. The manager uses descriptor names, types and offsets for conversion and validation, without a JSON round trip.

The archived `config show` implementation explicitly prints four groups (telemetry, TCP Client, TCP Server, MQTT Client). The manager patch adds UDP, HTTP Client and FTP Client to generic get/set. Confirm or extend `config show` in the local checkout; a generic show implementation is not established by the supplied sources.

```text
config get telemetry gnss_interval_ms
config set telemetry gnss_interval_ms 10000
config get mqtt_client port
config get udp local_port
config get http_client timeout_ms
config get ftp_client passive_mode
```

These are current command examples, not a recorded full target test. Changes are RAM-only.

## 7. Historical verified terminal examples (before MQTT group)

```text
uart:~$ config set tcp_client port 5050
tcp_client.port updated: 5050
uart:~$ config get tcp_client port
5050
uart:~$ config get tcp_client enabled
true
uart:~$ config get tcp_client host
192.168.1.100
uart:~$ config get tcp_server max_clients
3
uart:~$ config get tcp_server bind_address
0.0.0.0
uart:~$ config get tcp_client unknown
Unsupported parameter: unknown
uart:~$ config get mqtt_client port
Unsupported service: mqtt_client
# Historical output; MQTT is now a supported manager group.
```

| Hardware test | Result |
|---|---|
| SET all nine parameters and SHOW | PASS |
| Invalid boolean and IPv4 | PASS (-22) |
| Invalid port and max clients | PASS (-34) |
| Unknown SET parameter | PASS |
| Configuration unchanged after rejected updates | PASS |
| GET BOOL, INT32, STRING across both services | PASS |
| GET unknown parameter and service | PASS |
| SET followed by GET and SHOW | PASS |
| Clean startup after removing temporary main test | PASS |

Not every GET field was individually exercised; all three supported types and both service paths were covered.

## 8. Memory and operational considerations

Handlers execute in the existing shell thread. Local snapshots consume stack; no new application shell thread is required. A build before GET was added reported 245684 bytes Flash and 71712 bytes RAM; this is total firmware usage, not isolated shell overhead. Final GET footprint, stack high-water usage and shell-disabled build remain unmeasured.

Runtime changes persist when CONFIG_APP_CONFIG_PERSISTENT is enabled. The default JSON is loaded at boot. No automatic live service reconfiguration is implemented. A getter/setter pair is not an atomic read-modify-write transaction; coordinate writers when introducing HTTP alongside shell. SHOW obtains separate service snapshots, not one atomic global snapshot.

## 9. Next steps

Verify generic get/set for all eight groups on target, expand `config show` if necessary, and confirm validation errors preserve previous values. Saving is automatic when enabled. No factory reset command is provided. See [Configuration Manager](03_configuration_manager.md).

## References

- [Zephyr Shell documentation](https://docs.zephyrproject.org/latest/services/shell/index.html)
- [Zephyr v4.3.0 shell header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/shell/shell.h)
- [Configuration Manager](03_configuration_manager.md)


## USB modem console

With the shell alias wrapper enabled, use uppercase `AT` or `modem AT`. A pipe can open before a booting modem answers. `usbh device list` reports enumerated devices. `usbh disable` and `usbh enable` affect every device on the host controller and interrupt sockets on ECM. Reserve these commands for controlled diagnostics. See [manual AT and interface selection](13_cellular_modem_integration.md).
