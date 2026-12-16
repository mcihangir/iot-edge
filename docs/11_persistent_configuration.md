# 11 — Persistent Configuration

See [Wi-Fi, MQTT and FTP credentials](19_credentials.md) for the current v1 schema, shell examples, masked partial updates and verification scope.

Legacy network records overlay the embedded defaults, retaining missing cellular fields. Stored credentials are plaintext JSON. Network changes use `iot_edge/v1/network`. Existing keys remain unchanged. Missing network records leave the embedded network defaults in effect.


**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Date:** 2026-12-07  
**Status:** Implemented; host simulation and STM32 target build, Shell save and reset/restore passed. Power-cycle and Web acceptance pending.

## 1. Design

Configuration Manager remains the only owner of `runtime_config`. The same native JSON descriptors serve defaults, HTTP GET/PUT and persistent storage. `config_storage.c` is a private Settings adapter; it does not know the application structures or validation rules. No separate thread or service-specific persistence API is introduced.

![Persistent configuration architecture](assets/persistent_configuration/architecture.svg)

## 2. Record format

Each changed service has an independent Settings key under `iot_edge/v1/`. Its value is the complete service JSON object, without the service-name wrapper or terminating NUL. For example:

Key: `iot_edge/v1/tcp_client`

```json
{"enabled":true,"host":"10.134.104.208","port":50005,"connect_timeout_ms":5000,"reconnect_interval_ms":10000}
```

If only TCP Client and MQTT Client have changed, only those two application keys exist. The other six services have no persistent record. An update to UDP adds its own key and does not rewrite the TCP or MQTT values. The Settings backend may independently maintain its own internal metadata and garbage collection.

| Service | Key suffix | After changing TCP and MQTT only |
|---|---|---|
| Telemetry | telemetry | Default |
| TCP Client | tcp_client | Persistent |
| TCP Server | tcp_server | Default |
| MQTT Client | mqtt_client | Persistent |
| UDP | udp | Default |
| HTTP Client | http_client | Default |
| FTP Client | ftp_client | Default |

![Independent records and actual reset values](assets/persistent_configuration/service_records.svg)

## 3. Boot

![Boot and restore flow](assets/persistent_configuration/boot_restore.svg)

Missing service records leave their defaults untouched. Missing fields within a stored JSON object retain the corresponding firmware defaults. Invalid recognized records are rejected as a whole. The merge uses a temporary service union and the same `config_validate()` function as runtime updates. No application save or change event is emitted during restore. The NVS backend may perform its own housekeeping during mount/load.

A storage initialization error is logged and services can start with defaults. Subsequent changed updates are rejected with `-EIO` rather than silently accepting volatile data. A detected read error is logged; valid independent records still load. In Zephyr v4.3.0, `settings_load_subtree_direct()` does not propagate all backend enumeration errors, so absence and certain backend failures cannot always be distinguished.

### 3.1. Callback and buffer ownership

`config_load_persistent()` initializes storage, then calls:

```c
config_storage_load(storage_json, sizeof(storage_json), config_restore);
```

The adapter passes a local context (`buffer`, `size`, `apply`, `restored_count`, `error`) to `settings_load_subtree_direct()`. The callback `config_storage_read()` receives a relative key such as `tcp_client`, reads the stored JSON through `read_cb()` into the shared buffer, appends a NUL and calls `ctx->apply(key, ctx->buffer, length)`. The supplied function is `config_restore()`. It resolves the descriptor by name, merges into a temporary service union, validates and copies to the corresponding member of `runtime_config`. The next record reuses the same buffer; no service retains a pointer to it. Record iteration order is not guaranteed (the target restored MQTT before TCP). The restored count measures successful applications, not the total number of physical NVS entries.

## 4. Runtime update transaction

![Runtime save transaction](assets/persistent_configuration/save_transaction.svg)

The existing mutex serializes the whole transaction. The synchronous write is deliberate for this low-frequency configuration use case. An encoding or reported storage failure leaves the old runtime snapshot unchanged. The round-trip check prevents accepting values that the current Zephyr JSON codec cannot restore (including some escaped fixed-buffer strings); it uses the same schema and a mutex-protected scratch union. There is no per-service duplicate schema. A shared 3072-byte JSON buffer and scratch union add static RAM use; verify actual RAM and stack headroom on target. Physical power-loss behavior still requires testing.

### 4.1. Save granularity and diagnostics

Changing only `tcp_client.port` still encodes the complete TCP Client service object. `config_storage_save()` builds the key with `snprintf()` and passes it and the JSON bytes to `settings_save_one()`. This is service-level persistence, not field-level or whole-application persistence. An identical value is filtered by `config_has_changed()` before storage is called. The storage adapter logs initialization, loading, successful restores (service and byte count), restored count, save success and errors. `LOG_DBG` read details are suppressed by the current `LOG_LEVEL_INF`. JSON contents are not logged. The tested build also logs save success in Configuration Manager; removing that duplicate INFO line is optional cleanup and has not been confirmed.

## 5. Build and Flash

```ini
CONFIG_FLASH=y
CONFIG_FLASH_PAGE_LAYOUT=y
CONFIG_FLASH_MAP=y
CONFIG_NVS=y
CONFIG_NVS_DATA_CRC=y
CONFIG_SETTINGS=y
CONFIG_SETTINGS_NVS=y
CONFIG_APP_CONFIG_PERSISTENT=y
```

The application option depends on `APP_CONFIG_RUNTIME` and `SETTINGS_NVS`. Setting `CONFIG_APP_CONFIG_PERSISTENT=n` keeps the earlier volatile behavior. To remove the Zephyr storage subsystem completely, disable its corresponding options as well, if unused elsewhere.

The upstream NUCLEO-H563ZI DTS defines `storage_partition` at flash offset `0x1f0000` with size `0x10000` (64 KiB). No board overlay change is made. Verify the generated `zephyr.dts` and `.config` after building. Do not mass erase when testing retention or updating firmware. Existing NVS data without data CRC is not compatible with enabling `NVS_DATA_CRC`; a fresh test partition may be required.

```sh
west build -b nucleo_h563zi -p always applications/iot-edge
```

Run from the west workspace root; adjust the path if needed. Flash only after reviewing the selected runner and erase behavior.

## 6. Validation

Host tests compile the actual application configuration manager, storage adapter and schema source with GCC. Zephyr kernel, Settings and JSON library interfaces are mocked (JSON codec uses json-c). This validates application control flow, not the real NVS driver, native Zephyr parser, concurrency, timing or hardware persistence.

| Host test | Result |
|---|---|
| Empty simulated storage; no application writes at boot | PASS |
| JSON and field updates; two independent complete service records | PASS |
| Simulated reboot; restore records; preserve missing service defaults; no write/event | PASS |
| Same value and validation failure; no write/event | PASS |
| Injected save failure; old RAM retained | PASS |
| Partial record, malformed/invalid record, unknown key, read error, other namespace | PASS |
| Third service update independent | PASS |
| Backend unavailable; defaults; changed update rejected | PASS |
| Persistence disabled; runtime enabled | PASS |
| Runtime and persistence disabled | PASS |

### 6.1. STM32 target evidence — 2026-12-07

The user reported a successful build and provided UART logs from the running NUCLEO-H563ZI. The first boot initialized Settings and restored no service configurations. The Shell commands below saved two independent full service objects:

```sh
config set tcp_client port 50005
config set mqtt_client keepalive_sec 120
```

Observed save and subsequent reset logs (timestamps omitted):

```text
<inf> config_storage: Configuration saved: tcp_client (109 bytes)
<inf> config_storage: Configuration saved: mqtt_client (254 bytes)
<inf> config_storage: Persistent storage initialized
<inf> config_storage: Loading persistent configurations
<inf> config_storage: Configuration restored: mqtt_client (254 bytes)
<inf> config_storage: Configuration restored: tcp_client (109 bytes)
<inf> config_storage: Persistent configurations loaded: 2
<inf> config_manager: Configuration initialized
```

Read-back after reset:

| Shell command | Observed | Result |
|---|---:|---|
| `config get tcp_client port` | 50005 | PASS — persistent |
| `config get mqtt_client keepalive_sec` | 120 | PASS — persistent |
| `config get udp port` | 5001 | PASS — default |

Two service records were restored (363 JSON bytes in total, excluding Settings/NVS metadata). The other four unmodified services are expected to retain their defaults but were not individually read back. The generated `.config`, final DTS and measured flash/stack usage were not supplied. The observed boot is a reset, not a separately documented physical power-cycle.

### 6.2. Remaining target acceptance

- [x] Build and run on STM32; successful storage initialization and first boot.
- [x] Save TCP and MQTT through Shell; restore both on reset; verify TCP, MQTT and UDP values.
- [ ] Physically remove power and restore it without reflashing; check saved values.
- [ ] Change a parameter through Web / HTTP PUT and verify after reset.
- [ ] Set the same value again and an invalid value; verify no save log and correct result.
- [ ] Verify other unchanged services, independent third-service update and native JSON edge cases if required.
- [ ] Inspect generated partition/Kconfig, flash/stack headroom and interrupted-write behavior before production use.

## 7. Deferred work

Factory reset (per-service and/or all application keys) is explicitly deferred by the project owner. Schema migrations for incompatible changes, and a hardware power-interruption test remain separate tasks. No erase/reset shell command is introduced by this revision. `iot_edge/v1` is a storage format namespace, not an automatic migration mechanism. Credentials added in the future must not be treated as secure merely because NVS is non-volatile.

## 8. Next development topic

The architecture roadmap identifies Service State Reporting as the next topic after basic persistence acceptance. The current HTTP status handler already reads Network Manager and TCP Client states, but MQTT is reported as `Unknown`. Begin with real MQTT lifecycle reporting and a read-only state getter, then share that state with the HTTP dashboard and system telemetry using the existing data model and JSON schema. Unimplemented transports must not report a connected state. Configuration enablement and actual runtime state are separate concepts. Avoid a new state-manager thread or SMF conversion unless a concrete need is established.

## References

- [Zephyr v4.3.0 Settings API](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/settings/settings.h)
- [Settings store implementation](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/subsys/settings/src/settings_store.c)
- [Settings NVS backend](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/subsys/settings/src/settings_nvs.c)
- [Settings Kconfig](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/subsys/settings/Kconfig)
