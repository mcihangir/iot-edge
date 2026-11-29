# 03 — Configuration Manager

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Status:** Baseline completed and hardware tested; persistence, nested presence validation and live reconfiguration deferred.

## 1. Purpose and architecture

The application owns a central, thread-safe runtime configuration. Services obtain independent snapshots through typed APIs rather than accessing global variables. Default values are embedded in firmware; runtime changes do not require rebuilding, but are currently volatile.

![Application configuration architecture](assets/configuration_manager/architecture.svg)

## 2. Source organization

```text
config/default_config.json
include/config_types.h
include/config_manager.h
src/config_manager/
  config_manager.c
  config_validation.c
  config_validation.h
  config_shell.c
  config_param_descr.h
  config_param_tables.h
  descriptors/
    config_descriptors.h
    tcp_client_config_descr.h
    tcp_server_config_descr.h
```

Public types and APIs are separated from private descriptors and validation. Descriptor headers contain static tables and should be included only by the parsing translation unit.

## 3. Default configuration and runtime representation

```json
{
    "config_version": 1,
    "tcp_client": {
        "enabled": true,
        "host": "192.168.1.100",
        "port": 5000,
        "connect_timeout_ms": 5000,
        "reconnect_interval_ms": 10000
    },
    "tcp_server": {
        "enabled": false,
        "bind_address": "0.0.0.0",
        "port": 6000,
        "max_clients": 3
    }
}
```

```c
#define CONFIG_HOST_MAX_LEN 256
#define CONFIG_BIND_ADDR_MAX_LEN 46
struct tcp_client_config {
    bool enabled;
    char host[CONFIG_HOST_MAX_LEN];
    int32_t port;
    int32_t connect_timeout_ms;
    int32_t reconnect_interval_ms;
};
struct tcp_server_config {
    bool enabled;
    char bind_address[CONFIG_BIND_ADDR_MAX_LEN];
    int32_t port;
    int32_t max_clients;
};
struct app_config {
    int32_t config_version;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
};
```

`host` is a remote host name or IP; `bind_address` is a local IPv4 address. `0.0.0.0` means all local IPv4 addresses. DNS resolution and actual service integration are separate tasks.

## 4. Build-time embedding

![Build and parsing flow](assets/configuration_manager/build_and_parse.svg)

```cmake
generate_inc_file_for_target(app
    ${CMAKE_CURRENT_SOURCE_DIR}/config/default_config.json
    ${CMAKE_CURRENT_BINARY_DIR}/default_config.inc
)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
```

Inside the configuration manager:

```c
static const char default_json[] = {
#include "default_config.inc"
    '\0'
};
static struct app_config runtime_config;
```

The generated include contains comma-separated byte values, not a separate runtime file. The preprocessor inserts these bytes into the initializer. The explicit terminator is needed because this is an initializer list, not a string literal. The constant normally resides in read-only firmware storage; confirm placement using the linker map.

```c
char json_data[sizeof(default_json)];
memcpy(json_data, default_json, sizeof(default_json));
ret = json_obj_parse(json_data,
                     sizeof(json_data) - 1,
                     app_config_descr,
                     ARRAY_SIZE(app_config_descr),
                     &runtime_config);
```

Zephyr's parser requires writable input. The local copy is temporary; fixed-size string arrays using `JSON_TOK_STRING_BUF` retain their own data after the function returns. No application heap allocation is needed for this representation.

## 5. Descriptor-based parsing

```c
JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                         "host", host, JSON_TOK_STRING_BUF)
```

The descriptor maps the JSON key to a C member, type and offset. Explicit named descriptors decouple JSON names from C member names. Boolean fields use `JSON_TOK_TRUE`, integer fields use `JSON_TOK_NUMBER`, and nested structures use `JSON_OBJ_DESCR_OBJECT_NAMED`.

`json_obj_parse()` returns a signed 64-bit result: negative errno on failure, otherwise a presence bitmask. `ARRAY_SIZE` supplies the descriptor count, not the byte size.

```c
#define CONFIG_REQUIRED_MASK ((1ULL << ARRAY_SIZE(app_config_descr)) - 1ULL)
```

| Root field | Bit | Mask |
|---|---:|---:|
| config_version | 0 | 0x01 |
| tcp_client | 1 | 0x02 |
| tcp_server | 2 | 0x04 |

All three present: `0x07` (binary 111). Missing version: `0x06`. Check negative results before comparing the mask. The shift formula requires a descriptor count below 64.

## 6. Validation

![Validation flow](assets/configuration_manager/validation.svg)

Value validation is separate from parsing and is reused by setters. Current application policy:

| Parameter | Rule |
|---|---|
| Version | 1 |
| Host | Nonempty, NUL-terminated within array |
| Port | 1–65535 |
| Connect timeout | 1–60000 ms |
| Reconnect interval | 1–3600000 ms |
| Bind address | IPv4 syntax via zsock_inet_pton |
| Max clients | 1–10 |

These timeout/client limits are application decisions. `memchr` performs a bounded search for the string terminator. Invalid values return `-EINVAL` or `-ERANGE`. Both services are validated even when disabled. IPv4 syntax validation does not prove that an address belongs to a local interface. The socket validation introduces a networking dependency that needs review for networking-disabled builds.

**Known limitation:** the root mask does not report nested field presence. Missing boolean fields may be indistinguishable from explicit false. Nested presence validation is deferred; no raw-object parsing redesign has been implemented.

## 7. Synchronization and runtime API

```c
K_MUTEX_DEFINE(config_mutex);
K_EVENT_DEFINE(config_event);
#define CONFIG_EVENT_READY BIT(0)
#define CONFIG_EVENT_FAILED BIT(1)
```

Initialization publishes READY only after successful parsing and validation, or FAILED on error. `k_event_wait(..., false, K_FOREVER)` waits for either bit without clearing it. `k_event_post` ORs bits into the event. The design assumes one-time initialization. Calling a blocking getter before initialization from the same main thread would deadlock; these APIs are not ISR APIs.

```c
int config_manager_get_tcp_client(struct tcp_client_config *config);
int config_manager_set_tcp_client(const struct tcp_client_config *config);
int config_manager_get_tcp_server(struct tcp_server_config *config);
int config_manager_set_tcp_server(const struct tcp_server_config *config);
```

Getters wait for readiness, acquire the mutex, copy the complete struct and unlock. Setters validate the caller's snapshot before locking and replacing the runtime struct. Struct assignment copies embedded arrays too. A getter/setter pair is not an atomic read-modify-write transaction; concurrent writers may lose updates. Caller-owned setter input must remain stable during the call.

## 8. Kconfig and memory

`APP_CONFIG_MANAGER` selects `JSON_LIBRARY` and `EVENTS`; CMake conditionally includes the manager and validation sources. Enable with `CONFIG_APP_CONFIG_MANAGER=y`.

Observed runtime struct size: 332 bytes. Default JSON size varies with formatting (359 bytes in the final boot log). Main stack was increased from 1024 to 4096 bytes after a stack overflow during parsing and snapshot testing. Stack reservation is not released when a local variable goes out of scope; its space becomes reusable within that stack. Measure actual stack high-water usage later. Logging buffer sizing should also be reviewed if messages are dropped.

## 9. Test status

| Test | Status |
|---|---|
| Embedded JSON and fixed-array decoding | Passed on target |
| Getter snapshot and client setter | Passed |
| Blocking getter / READY and FAILED | Passed |
| Invalid client port setter, runtime unchanged | Passed |
| Invalid default port 99999 | Passed: -34 |
| Missing root version | Passed: -22 |
| Nested required field detection | Deferred |
| All nine service parameters updated via shell | Passed on target |
| Invalid boolean, port, max clients, IPv4 and unknown parameter | Passed; runtime unchanged |
| Concurrent stress, exhaustive string boundaries | Pending |

Final boot log confirms default port 5000 and no temporary main test output. Shell changes are lost on reboot.

## 10. Roadmap

Next: 05 — HTTP Server & Web Configuration Interface. Reuse typed getters/setters and validation for a browser-based configurator. Start with HTTP on a trusted local network, then evaluate HTTPS/TLS. Add JSON serialization and safe update handling; coordinate concurrent writers and define multi-service update semantics before exposing writes.

Deferred: Flash/NVS persistence, save/load/factory reset, Zbus change notification, live service reconfiguration and remote MQTT configuration. Runtime updates currently neither persist across reset nor automatically reconfigure live TCP sessions.

## References

- [Zephyr v4.3.0 JSON header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/data/json.h)
- [Zephyr v4.3.0 JSON implementation](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/lib/utils/json.c)
- [Zephyr events](https://docs.zephyrproject.org/latest/kernel/services/synchronization/events.html)
- [Zephyr mutexes](https://docs.zephyrproject.org/latest/kernel/services/synchronization/mutexes.html)
