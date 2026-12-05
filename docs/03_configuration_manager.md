# 03 — Configuration Manager

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-04  
**Status:** Core, Shell and HTTP TCP Client configuration tested on target. Live service reconfiguration and persistence pending.

## 1. Purpose and architecture

A central manager owns the runtime configuration. Internal services read C structure snapshots; Shell uses field/value strings; HTTP uses JSON. Future MQTT, TCP and UART configuration interfaces can reuse the same public API. No separate configuration API layer or dedicated manager thread is required.

![Architecture](assets/configuration_manager/architecture.svg)

## 2. Source organization

```text
config/default_config.json
include/config_types.h
include/config_manager.h
src/config_manager/config_manager.c
src/config_manager/config_schema.h
src/shell/shell_config.c
src/services/http/http_server.c
```

The previous service-specific setters and separate descriptor/validation files are superseded by a common manager using native Zephyr JSON descriptors.

## 3. Default configuration and runtime representation

Example defaults (TCP Client enable state can be changed for testing):

```json
{
    "version": 1,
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
enum config_id {
    CONFIG_TCP_CLIENT = 0,
    CONFIG_TCP_SERVER,
    CONFIG_ID_COUNT
};
struct tcp_client_config {
    bool enabled;
    char host[256];
    int32_t port;
    int32_t connect_timeout_ms;
    int32_t reconnect_interval_ms;
};
struct tcp_server_config {
    bool enabled;
    char bind_address[46];
    int32_t port;
    int32_t max_clients;
};
struct app_config {
    int32_t version;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
};
```

Fixed arrays own their string contents. The current TCP implementation accepts IPv4 addresses; DNS resolution is a future service feature. The server configuration exists even though the TCP Server service is not implemented.

## 4. Build-time embedding and initialization

![Build and initialization](assets/configuration_manager/build_and_parse.svg)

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

`config_init()` copies the embedded JSON into a temporary writable array, clears the runtime structure, parses it, checks the root presence mask and version, and validates each service. `main()` calls initialization before starting dependent services and stops initialization on failure. There is no persistent writable JSON copy or readiness-event wait in the current design.

The root mask is `0x07`: version (bit 0), tcp_client (bit 1), tcp_server (bit 2). Negative parser results are errors. The previous key `config_version` must not be used with the current `version` descriptor. Nested required-field presence is not fully enforced.

## 5. Native descriptor schema

```c
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, host, JSON_TOK_STRING_BUF)
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, port, JSON_TOK_NUMBER)
JSON_OBJ_DESCR_PRIM(struct tcp_client_config, enabled, JSON_TOK_TRUE)
```

Native descriptors supply field name, offset, type and size. `config_service` associates an ID and name with the service offset, size, descriptor array and field count. This avoids maintaining a second field metadata table. The root descriptor uses nested objects. Descriptor tables are constant; runtime storage is a single `app_config`.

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

Service names use underscores (`tcp_client`, `tcp_server`). The HTTP URL uses hyphens. The service name is passed separately from JSON. APIs run in thread context, not ISR context. JSON input must be writable. Integer-returning APIs return zero on success or negative errno on failure.

## 7. Validation and atomic updates

![Update transaction](assets/configuration_manager/validation.svg)

The mutex covers snapshot, parsing/conversion, validation and commit. A temporary union holds only one service. Unspecified fields retain their previous values. A failed validation leaves the entire runtime configuration unchanged. Field setters use the same validation/commit path without a JSON round trip. Comparisons use described fields rather than structure padding.

| Parameter | Current policy |
|---|---|
| version | 1 |
| host / bind_address | Nonempty string |
| port | 1–65535 |
| connect_timeout_ms | 100–60000 |
| reconnect_interval_ms | 100–3600000 |
| max_clients | 1–10 |

Field setter checks string capacity, integer conversion and boolean syntax (`true/false`, `1/0`). Full IP syntax validation is not part of the current simplified policy. Unknown JSON fields mixed with recognized fields, duplicate keys, escaping, fixed-buffer termination and malformed trailing input require dedicated parser tests. Do not interpret the successful rollback test as proof of strict JSON validation.

## 8. Change notification

`K_EVENT_DEFINE(config_event)` provides one bit per service (`BIT(id)`, maximum 32 IDs). A successful changed commit posts the bit after unlocking. Unchanged or rejected updates do not intentionally post. `config_wait_changed()` uses `k_event_wait_safe()` to consume the bit. Notifications can coalesce; consumers must read the latest snapshot. This is not a queued broadcast to multiple independent consumers of the same bit.

Live service reconfiguration is pending. The current TCP Client does not yet consume the event or reconnect automatically on a configuration change.

## 9. Shell and HTTP integration

```text
config show
config get tcp_client port
config set tcp_client port 5050
config get tcp_server max_clients
config set tcp_server max_clients 5
```

Shell accesses public APIs only. HTTP uses `GET` and `PUT /api/v1/config/tcp-client`; partial update is supported. See [HTTP Server](05_http_server.md). TCP Server HTTP endpoint is not registered yet.

## 10. Kconfig and memory

```ini
CONFIG_JSON_LIBRARY=y
CONFIG_APP_CONFIG_RUNTIME=y
CONFIG_APP_CONFIG_SHELL=y
```

Core initialization and structure getter remain available when runtime configuration is disabled. `APP_CONFIG_RUNTIME` selects events; `APP_CONFIG_SHELL` depends on runtime configuration and Shell. The mutex remains unconditional. HTTP runtime-off guards and the disabled build still require verification.

Current structure footprint is 332 bytes (client 272, server 56, version 4). A recent symbol report showed 368 bytes of manager static RAM including mutex, event and logging metadata. Temporary JSON and service snapshots consume caller stack; they are not extra persistent buffers. Main stack is configured to 4096 bytes. Re-measure after adding new configuration groups.

## 11. Target test record — 2026-12-04

| Test | Result |
|---|---|
| Boot initialization | PASS |
| Shell show/get/set (string, integer, boolean) | PASS |
| HTTP GET and PUT | PASS |
| HTTP update visible through Shell | PASS: port 5003 |
| Partial PUT `{ "port": 5050 }` | PASS: 204; other fields unchanged |
| Invalid PUT `{ "port": 70000, "enabled": true }` | PASS: 400 |
| Readback after invalid PUT | PASS: port 5050, enabled false |
| TCP Server HTTP GET | Expected 404; endpoint absent |
| Event consumption, concurrency stress, runtime-off build | Pending |

## 12. Roadmap

Keep the existing core. Add Telemetry and MQTT configuration groups next; extend HTTP with a common configuration handler after reviewing concurrent request ownership. Integrate runtime events into services. Persistent NVS storage, authentication and secret handling are future work. Runtime changes are currently volatile.

## References

- [Zephyr v4.3.0 JSON header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/data/json.h)
- [Zephyr v4.3.0 JSON implementation](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/lib/utils/json.c)
- [Zephyr events](https://docs.zephyrproject.org/latest/kernel/services/synchronization/events.html)
- [Zephyr mutexes](https://docs.zephyrproject.org/latest/kernel/services/synchronization/mutexes.html)
