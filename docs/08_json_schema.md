# 08 — Central JSON Schema

Ethernet has two fields. Wi-Fi has its own descriptor for enabled, priority, ssid, password and security. All fixed strings named `password` follow the [masking rules](19_credentials.md). Cellular has a dedicated descriptor for enabled, priority, apn, username, password and authentication. See [network configuration](14_network_config.md).


**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-06  
**Status:** Shared data models and codec refactored; native target build and wire-format regression tests remain open.

## 1. Responsibility and organization

`include/data_types.h` is the single definition site for shared application data models; `include/config_types.h` owns configuration models. `include/json_schema.h` declares the schema metadata, public schema objects and generic codec APIs. `src/json_schema.c` owns private native Zephyr descriptor arrays and the generic codec. No per-message encode/decode wrappers, extra JSON manager thread or duplicate parameter tables are needed.

```mermaid
flowchart LR
  P[Data providers] --> T[Telemetry Manager]
  T --> J[json_encode]
  H[HTTP Server] --> J
  C[Config Manager] --> J
  C --> D[json_decode]
  S[Private descriptor arrays / public schemas] --> J
  S --> D
  J --> B[Caller-owned JSON buffer]
  D --> V[Caller-owned typed structure]
```

## 2. Shared data models and ownership

| C structure | Producer / consumer | Schema |
|---|---|---|
| `gnss_data` | GNSS getter; Telemetry and HTTP | `schema_gnss` |
| `sensors_data` | Sensor getters fill fields in Telemetry | `schema_sensors` |
| `io_data` | I/O getter fills field in Telemetry | `schema_io` |
| `system_data` | Telemetry combines uptime, version and service states | `schema_system` |
| `system_info` | System Info provides immutable information to HTTP and Telemetry | `schema_system_info` |
| `services_status` | HTTP builds service strings | Nested status descriptor |
| `device_status` | HTTP builds dashboard snapshot | `schema_status` |

All seven are defined once in `data_types.h`, which depends only on standard C types. `gnss.h` and `system_info.h` include this header rather than redeclaring the models. The old parallel GNSS representation and manual conversions in HTTP and Telemetry are removed. Configuration models remain in `config_types.h`; IPC messages remain in `app_zbus.h`; private session and scheduler structures stay within their modules. There is no new global data store, allocation or worker thread. A later header reorganization can preserve the same C types and JSON contract.

```mermaid
flowchart LR
  DT[data_types.h] --> G[GNSS / System Info APIs]
  DT --> T[Telemetry / HTTP]
  DT --> J[json_schema.c]
  CT[config_types.h] --> J
  CT --> C[Configuration Manager]
  G --> T
  T -->|caller-owned snapshot| J
  J -->|JSON bytes| T
  T --> B[Zbus or HTTP response]
```

The caller initializes the message `type` field. `gnss_get_data()` writes only positioning fields and does not read or overwrite `type`. HTTP initializes it to `"gnss"`; Telemetry uses `telemetry_names[TELEMETRY_GNSS]`. The status handler uses a zero-initialized GNSS snapshot without encoding it directly. The provider remains independent of JSON APIs. A future physical GNSS driver must preserve this getter contract and synchronize mutable snapshots appropriately. The satellite count uses `uint32_t` to match the existing unsigned descriptor; JSON keys and units remain unchanged.

## 3. Native descriptor pattern

```c
struct json_schema {
    const struct json_obj_descr *fields;
    size_t field_count;
};
```

For example, the sensor schema uses this pattern (abridged from the source):

```c
static const struct json_obj_descr desc_json_sensors[] = {
    JSON_OBJ_DESCR_PRIM(struct sensors_data, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct sensors_data, temperature_mc, JSON_TOK_NUMBER)
};
const struct json_schema schema_sensors = {
    .fields = desc_json_sensors,
    .field_count = ARRAY_SIZE(desc_json_sensors)
};
```

The descriptor contains the field name, C member offset, token type and relevant size information. The public schema is immutable; the caller selects the matching C data type. `JSON_TOK_STRING_BUF` describes fixed arrays that own their string contents, while `JSON_TOK_STRING` uses pointers. `JSON_TOK_NUMBER` represents signed numeric fields; `JSON_TOK_UINT` and `JSON_TOK_UINT64` are used for unsigned fields. Nested objects reference other descriptor arrays.

## 4. Public codec contract

```c
int json_encode(const struct json_schema *schema,
                const void *data, char *buffer, size_t size);
int64_t json_decode(const struct json_schema *schema,
                    char *buffer, size_t length, void *data);
```

`json_encode()` validates arguments, delegates to `json_obj_encode_buf()` and returns the encoded length excluding NUL, or negative errno. The caller must supply enough storage and must not send uninitialized data after failure. `json_decode()` requires a writable input buffer, returns a field presence bitmap or negative errno, and rejects field counts of zero or at least 63. Decoding can modify input and destination; pointer-based strings may reference the input buffer. Keep it alive as long as such pointers are used. Configuration uses fixed string arrays and validates before committing. The codec alone does not enforce business constraints or atomic updates.

```c
struct sensors_data data = {
    .type = "sensors",
    .temperature_mc = 33813,
};
char buffer[256];
int len = json_encode(&schema_sensors, &data, buffer, sizeof(buffer));
/* On success, len is the number of JSON bytes, excluding NUL. */
```

Result: `{"type":"sensors","temperature_mc":33813}`.

## 5. Schema inventory

| Schema | Consumer / purpose |
|---|---|
| `schema_gnss` | Telemetry and HTTP GNSS, fixed-point coordinates |
| `schema_sensors` | Temperature telemetry |
| `schema_io` | Logical I/O state |
| `schema_system` | Periodic uptime/version/network/TCP state |
| `schema_system_info` | Relatively static hardware/firmware information |
| `schema_status` | Dashboard snapshot with nested service strings |
| `schema_config_network` | Nested Ethernet, Wi-Fi and cellular policy |
| `schema_config_telemetry` | Reporting settings |
| `schema_config_tcp_client` / `schema_config_tcp_server` | TCP configuration |
| `schema_config_mqtt_client` | MQTT configuration |
| `schema_config_udp` | UDP configuration |
| `schema_config_http_client` / `schema_config_ftp_client` | Future transport settings |
| `schema_config_app` | Root default configuration and version |

The refactored source retains fifteen public schema objects. The root describes version plus eight groups. The nested `services_status` descriptor includes UDP and the other existing named service keys. The C type renaming does not rename JSON keys. An absent or unknown service state is not an inferred disabled state in the UI.

## 6. Adding a new data model

1. Reuse an existing model when possible; otherwise define a shared C model once in `data_types.h`, with explicit units and bounded types.
2. Add the private descriptor array and public schema declaration/definition.
3. Call the generic codec in the owning producer or API handler.
4. Validate length, field presence and semantic ranges where appropriate.
5. Update this inventory and consumer documentation; test missing, malformed, oversized and boundary values.

For config groups also update `config_id`, `app_config`, embedded defaults, manager registry, validation and any HTTP resource registration. Do not duplicate descriptors in Shell or HTTP. `config_get_json()` returns zero on success, unlike `json_encode()` which returns the length.

## 7. Refactoring verification

Host-side GNSS getter, telemetry and HTTP tests use real application logic with mocked Zephyr/JSON interfaces where required. They check caller-owned `type`, provider fields and selected schemas, but do not exercise the native Zephyr JSON encoder or physical target. Perform a pristine target build, compare GNSS/telemetry JSON keys and values, and exercise HTTP GET/PUT before accepting the refactor. No measured stack or RAM reduction is claimed; local duplicate instances are removed, but actual allocation depends on compiler optimization.

## References

- [Zephyr v4.3.0 JSON header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/data/json.h)
- [Configuration Manager](03_configuration_manager.md)
- [Telemetry Manager](06_telemetry_manager.md)
- [HTTP Server](05_http_server.md)
