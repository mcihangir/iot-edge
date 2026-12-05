# 08 — Central JSON Schema

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-05  
**Status:** Shared codec implemented; schema compatibility and boundary tests remain open.

## 1. Responsibility and organization

`include/json_schema.h` declares typed data models and public schema objects. `src/json_schema.c` owns private native Zephyr descriptor arrays and the generic codec. No per-message encode/decode wrappers, extra JSON manager thread or duplicate parameter tables are needed.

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

## 2. Native descriptor pattern

```c
struct json_schema {
    const struct json_obj_descr *fields;
    size_t field_count;
};
```

For example, the sensor schema uses this pattern (abridged from the source):

```c
static const struct json_obj_descr desc_json_sensors[] = {
    JSON_OBJ_DESCR_PRIM(struct data_sensors, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct data_sensors, temperature_mc, JSON_TOK_NUMBER)
};
const struct json_schema schema_sensors = {
    .fields = desc_json_sensors,
    .field_count = ARRAY_SIZE(desc_json_sensors)
};
```

The descriptor contains the field name, C member offset, token type and relevant size information. The public schema is immutable; the caller selects the matching C data type. `JSON_TOK_STRING_BUF` describes fixed arrays that own their string contents, while `JSON_TOK_STRING` uses pointers. `JSON_TOK_NUMBER` represents signed numeric fields; `JSON_TOK_UINT` and `JSON_TOK_UINT64` are used for unsigned fields. Nested objects reference other descriptor arrays.

## 3. Public codec contract

```c
int json_encode(const struct json_schema *schema,
                const void *data, char *buffer, size_t size);
int64_t json_decode(const struct json_schema *schema,
                    char *buffer, size_t length, void *data);
```

`json_encode()` validates arguments, delegates to `json_obj_encode_buf()` and returns the encoded length excluding NUL, or negative errno. The caller must supply enough storage and must not send uninitialized data after failure. `json_decode()` requires a writable input buffer, returns a field presence bitmap or negative errno, and rejects field counts of zero or at least 63. Decoding can modify input and destination; pointer-based strings may reference the input buffer. Keep it alive as long as such pointers are used. Configuration uses fixed string arrays and validates before committing. The codec alone does not enforce business constraints or atomic updates.

```c
struct data_sensors data = {
    .type = "sensors",
    .temperature_mc = 33813,
};
char buffer[256];
int len = json_encode(&schema_sensors, &data, buffer, sizeof(buffer));
/* On success, len is the number of JSON bytes, excluding NUL. */
```

Result: `{"type":"sensors","temperature_mc":33813}`.

## 4. Schema inventory

| Schema | Consumer / purpose |
|---|---|
| `schema_gnss` | Telemetry and HTTP GNSS, fixed-point coordinates |
| `schema_sensors` | Temperature telemetry |
| `schema_io` | Logical I/O state |
| `schema_system` | Periodic uptime/version/network/TCP state |
| `schema_system_info` | Relatively static hardware/firmware information |
| `schema_status` | Dashboard snapshot with nested service strings |
| `schema_config_telemetry` | Reporting settings |
| `schema_config_tcp_client` / `schema_config_tcp_server` | TCP configuration |
| `schema_config_mqtt_client` | MQTT configuration |
| `schema_config_udp` | UDP configuration |
| `schema_config_http_client` / `schema_config_ftp_client` | Future transport settings |
| `schema_config_app` | Root default configuration and version |

The step-3 schema patch includes fourteen public schema objects. The root describes version plus seven groups. The supplied HTTP patch initializes UDP status, whereas the supplied step-3 status descriptor omits its serialized key. Verify the final synchronized `data_services` definition and descriptor in the local checkout. An absent service state is not a failure or an inferred disabled state in the UI.

## 5. Adding a new data model

1. Define the C model with explicit units and bounded types.
2. Add the private descriptor array and public schema declaration/definition.
3. Call the generic codec in the owning producer or API handler.
4. Validate length, field presence and semantic ranges where appropriate.
5. Update this inventory and consumer documentation; test missing, malformed, oversized and boundary values.

For config groups also update `config_id`, `app_config`, embedded defaults, manager registry, validation and any HTTP resource registration. Do not duplicate descriptors in Shell or HTTP. `config_get_json()` returns zero on success, unlike `json_encode()` which returns the length.

## References

- [Zephyr v4.3.0 JSON header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/data/json.h)
- [Configuration Manager](03_configuration_manager.md)
- [Telemetry Manager](06_telemetry_manager.md)
- [HTTP Server](05_http_server.md)
