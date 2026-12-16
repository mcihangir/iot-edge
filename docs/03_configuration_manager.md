# 03 — Configuration Manager

See [Wi-Fi, MQTT and FTP credentials](19_credentials.md) for the current v1 schema, shell examples, masked partial updates and verification scope.

**Network policy** is the eighth service. See [configuration and tests](14_network_config.md). The default file is authoritative. Historical examples below predate this service.


**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-07  
**Status:** Seven configuration groups and generic HTTP endpoints added; latest build reported working. Per-service Settings/NVS persistence implemented; target build, Shell save and reset/restore passed; power-cycle and Web tests pending.

## 1. Purpose and architecture

A central manager owns the runtime configuration. Internal services read C structure snapshots; Shell uses field/value strings; HTTP uses JSON. Future MQTT, TCP and UART configuration interfaces can reuse the same public API. No separate configuration API layer or dedicated manager thread is required.

The original architecture diagram is retained in `assets/configuration_manager/` as a historical illustration. The current codec is [centralized](08_json_schema.md).

## 2. Source organization

```text
config/default_config.json
include/config_types.h
include/config_manager.h
src/config_manager/config_manager.c
src/config_manager/config_storage.c
src/config_manager/config_storage.h
include/json_schema.h
src/json_schema.c
src/shell/shell_config.c
src/services/http/http_server.c
```

The previous service-specific setters and separate descriptor/validation files are superseded by a common manager using native Zephyr JSON descriptors.

## 3. Default configuration and runtime representation

The last complete archive contains the following four-group defaults (historical base, not a complete seven-group boot document):

```json
{
    "version": 1,
    "telemetry": {
        "enabled": true,
        "gnss_interval_ms": 10000,
        "sensors_interval_ms": 20000,
        "io_interval_ms": 30000,
        "system_interval_ms": 60000
    },
    "tcp_client": {
        "enabled": false,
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
    },
    "mqtt_client": {
        "enabled": true,
        "host": "broker.hivemq.com",
        "port": 1883,
        "client_id": "iot-edge-h563zi-test-8f31",
        "publish_topic": "iot-edge/h563zi-test-8f31/telemetry",
        "subscribe_topic": "iot-edge/h563zi-test-8f31/command",
        "keepalive_sec": 60,
        "reconnect_interval_ms": 10000
    }
}
```

The subsequent manager and schema patches add `udp`, `http_client`, and `ftp_client`. Their final default values and final `config_types.h` are not included in those patches; consult the local checkout for exact defaults and string capacities. The current root requires all eight nested objects and `version: 1`.

| Service name | Configuration fields |
|---|---|
| `network` | interface priorities, enable flags and cellular data profile |
| `telemetry` | enabled, gnss_interval_ms, sensors_interval_ms, io_interval_ms, system_interval_ms |
| `tcp_client` | enabled, host, port, connect_timeout_ms, reconnect_interval_ms |
| `tcp_server` | enabled, bind_address, port, max_clients |
| `mqtt_client` | enabled, host, port, client_id, publish_topic, subscribe_topic, keepalive_sec, reconnect_interval_ms |
| `udp` | enabled, host, port, local_port |
| `http_client` | enabled, url, timeout_ms |
| `ftp_client` | enabled, host, port, username, passive_mode, connect_timeout_ms |

Fixed arrays own configuration strings. `config_id` and `app_config` must contain matching entries for all eight services. The FTP schema deliberately describes connection parameters, not transfer operations. HTTP URL validation does not establish HTTPS implementation. TCP Client and MQTT Client are implemented; the TCP Server, UDP, HTTP Client and FTP Client schemas are configuration contracts.

## 4. Build-time embedding and initialization

Build pipeline: `default_config.json` → generated `default_config.inc` → writable startup copy → `json_decode(&schema_config_app, ...)` → validation → RAM configuration.

```cmake
generate_inc_file_for_target(app
    ${CMAKE_CURRENT_SOURCE_DIR}/config/default_config.json
    ${CMAKE_CURRENT_BINARY_DIR}/default_config.inc)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
```

```c
static const char default_config_json[] = {
#include "default_config.inc"
    0x00
};
static struct app_config runtime_config;
K_MUTEX_DEFINE(config_mutex);
```

`config_init()` copies the embedded JSON into a temporary writable array, clears the runtime structure, parses it, checks the root presence mask and version, and validates each service. `main()` calls initialization before starting dependent services and stops initialization on failure. After successful default validation, `config_init()` overlays available valid persistent service JSON using the same schema and validation. See [11 — Persistent Configuration](11_persistent_configuration.md). There is no readiness-event wait.

The updated root mask is `BIT64_MASK(schema_config_app.field_count)` (nine fields, `0x1FF`). It checks top-level presence, not every nested field. Negative parser results are errors. The previous key `config_version` must not be used with the current `version` descriptor. Nested required-field presence is not fully enforced.

## 5. Native descriptor schema

```c
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, host, JSON_TOK_STRING_BUF)
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, port, JSON_TOK_NUMBER)
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, enabled, JSON_TOK_TRUE)
```

Native descriptors supply field name, offset, type and size. `config_service` associates an ID and name with the service offset, size and pointer to a central `json_schema`. The schema provides the descriptor array and count. This avoids maintaining a second field metadata table. The root descriptor uses nested objects. Descriptor tables are constant; runtime storage is a single `app_config`.

## 6. Public API

```c
int config_init(void);
int config_get(enum config_id id, void *data, size_t size);
#if defined(CONFIG_APP_CONFIG_RUNTIME)
int config_get_json(const char *service, char *buffer, size_t size);
int config_set_json(const char *service, char *json, size_t length);
int config_get_field(const char *service, const char *field, char *value, size_t size);
int config_set_field(const char *service, const char *field, const char *value);
bool config_wait_changed(enum config_id id, k_timeout_t timeout);
#endif
```

| API | Purpose |
|---|---|
| config_get | Copy a complete service snapshot into caller storage; exact size required |
| config_get_json | Encode a service into a caller-owned buffer |
| config_set_json | Apply a partial JSON update to a named service |
| config_get_field | Convert a named field to a string |
| config_set_field | Parse and update one named field |
| config_wait_changed | Wait for and consume a service change bit |

Service names use underscores (`tcp_client`, `tcp_server`, etc.). The HTTP URL uses hyphens. The service name is passed separately from JSON. APIs run in thread context, not ISR context. JSON input must be writable. Integer-returning APIs return zero on success or negative errno on failure.

## 7. Validation and atomic updates

![Update transaction (conceptual)](assets/configuration_manager/validation.svg)

The mutex covers snapshot, parsing/conversion, validation and commit. A temporary union holds only one service. Unspecified fields retain their previous values. A failed validation leaves the entire runtime configuration unchanged. Field setters use the same validation/commit path. With persistence enabled, changed candidates from either setter are encoded and checked for JSON round-trip compatibility, then saved before the RAM commit. Comparisons use described fields rather than structure padding.

| Parameter | Current policy |
|---|---|
| version | 1 |
| host / bind_address | Nonempty string |
| port | 1–65535 |
| connect_timeout_ms | 100–60000 |
| reconnect_interval_ms | 100–3600000 |
| max_clients | 1–10 |
| Telemetry intervals | 0–INT32_MAX ms; zero disables group |
| MQTT keepalive_sec | 0–65535; nonempty ID/topics; publish topic cannot contain `+` or `#` |
| UDP local_port | 0–65535 |
| HTTP url | http:// or https://, nonempty authority start, no whitespace; not full URI validation |
| HTTP timeout_ms | 100–60000 |
| FTP username | Nonempty |

Field setter checks string capacity, integer conversion and boolean syntax (`true/false`, `1/0`). Full IP syntax validation is not part of the current simplified policy. Unknown JSON fields mixed with recognized fields, duplicate keys, escaping, fixed-buffer termination and malformed trailing input require dedicated parser tests. Do not interpret the successful rollback test as proof of strict JSON validation.

## 8. Change notification

`K_EVENT_DEFINE(config_event)` provides one bit per service (`BIT(id)`, maximum 32 IDs). A successful changed commit posts the bit after unlocking. Unchanged or rejected updates do not intentionally post. `config_wait_changed()` uses `k_event_wait_safe()` to consume the bit. Notifications can coalesce; consumers must read the latest snapshot. This is not a queued broadcast to multiple independent consumers of the same bit.

Telemetry waits on its event between deadlines. MQTT checks its configuration event during connection and active operation. A change cancels the old session and reloads the stored settings. It can also wake the reconnect wait. TCP checks its configuration event during connection and active operation, and waits on it when disabled or retrying.

## 9. Shell and HTTP integration

```text
config show
config get tcp_client port
config set tcp_client port 5050
config get tcp_server max_clients
config set tcp_server max_clients 5
```

Shell accesses public APIs only. HTTP exposes eight GET/PUT endpoints through one shared handler; see [HTTP Server](05_http_server.md). Shell generic get/set delegates to the manager, and the current summary includes Network, Telemetry, TCP Client, TCP Server and MQTT Client.

## 10. Kconfig and memory

```ini
CONFIG_JSON_LIBRARY=y
CONFIG_APP_CONFIG_RUNTIME=y
CONFIG_APP_CONFIG_SHELL=y
CONFIG_APP_CONFIG_PERSISTENT=y
```

Core initialization and structure getter remain available when runtime configuration is disabled. `APP_CONFIG_RUNTIME` selects events; `APP_CONFIG_SHELL` depends on runtime configuration and Shell. The mutex remains unconditional. The updated HTTP config resources are guarded by CONFIG_APP_CONFIG_RUNTIME; a runtime-off build still requires verification.

The old two-service footprint (332 bytes) is obsolete. Re-measure `sizeof(struct app_config)`, temporary union stack use, main stack headroom and symbol sizes after expansion. The archive uses a 4096-byte main stack. Avoid estimating exact RAM without the final type definitions and linker map.

## 11. Historical target test record — 2026-12-04 (two-group version)

| Test | Result |
|---|---|
| Boot initialization | PASS |
| Shell show/get/set (string, integer, boolean) | PASS |
| HTTP GET and PUT | PASS |
| HTTP update visible through Shell | PASS: port 5003 |
| Partial PUT `{ "port": 5050 }` | PASS: 204; other fields unchanged |
| Invalid PUT `{ "port": 70000, "enabled": true }` | PASS: 400 |
| Readback after invalid PUT | PASS: port 5050, enabled false |
| TCP Server HTTP GET | 404 in that historical build; now registered |
| Event consumption, concurrency stress, runtime-off build | Pending |

## 12. Roadmap

The seven-group firmware build was reported working on 5 December. Explicit per-endpoint GET/PUT and runtime transition results are not available for every group. Per-service persistence was verified on STM32 on 7 December: TCP and MQTT saved independently and restored after reset; UDP retained its default. Physical power-cycle, Web persistence and unchanged-value target tests remain pending. Factory reset is deferred. See [11 — Persistent Configuration](11_persistent_configuration.md).

## References

- [Zephyr v4.3.0 JSON header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/data/json.h)
- [Zephyr v4.3.0 JSON implementation](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/lib/utils/json.c)
- [Zephyr events](https://docs.zephyrproject.org/latest/kernel/services/synchronization/events.html)
- [Zephyr mutexes](https://docs.zephyrproject.org/latest/kernel/services/synchronization/mutexes.html)
