# 06 — Telemetry Manager

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-05  
**Status:** Periodic telemetry and end-to-end MQTT publication demonstrated on target.

## 1. Purpose and architecture

The Telemetry Manager is the producer of application-level telemetry. It determines **what data is reported and when**. It reads the current values from data providers, encodes a bounded JSON message, and publishes that message to the application Zbus channel. It does not establish network connections, select MQTT topics or perform transport I/O.

![Telemetry architecture](assets/telemetry_manager/architecture.svg)

The reporting schedule and the acquisition schedule are independent. For example, the temperature driver may refresh its cached measurement every 20 seconds while the Telemetry Manager reports that measurement at a separately configured interval. GNSS is currently simulated, rather than acquired from a physical GNSS receiver. The I/O and system providers expose their current state on demand.

The MQTT service consumes already encoded messages; it has no dependency on the GNSS or temperature implementation or on the telemetry reporting intervals. A future TCP service can consume the same channel independently.

## 2. Source organization

```text
include/telemetry_manager.h
include/app_zbus.h
include/config_types.h
src/telemetry/telemetry_manager.c
src/ipc/app_zbus.c
src/config_manager/config_manager.c
src/main.c
prj.conf
CMakeLists.txt
```

The source paths and symbols here follow the later implementation discussed and tested in the project session. The earlier telemetry archive contains a different directory layout and some earlier symbol names; see Section 10.

## 3. Runtime configuration

Example of the configuration used for the target test (intervals in milliseconds):

```json
{
    "telemetry": {
        "enabled": true,
        "gnss_interval_ms": 10000,
        "sensors_interval_ms": 20000,
        "io_interval_ms": 30000,
        "system_interval_ms": 60000
    }
}
```

| Parameter | Meaning |
|---|---|
| `enabled` | Master reporting switch; does not stop sensor acquisition |
| `gnss_interval_ms` | Period for position and fix status |
| `sensors_interval_ms` | Period for sensor measurements |
| `io_interval_ms` | Period for I/O state |
| `system_interval_ms` | Period for system status |

Zero disables the individual report group; negative intervals are invalid. The manager obtains its configuration with `config_get(CONFIG_TELEMETRY, &config, sizeof(config))`. Runtime persistence is outside the scope of the telemetry service.

## 4. Single-thread scheduler

One statically created thread handles all four independently scheduled groups. Each group retains only scheduling metadata, not a permanent duplicate of all sensor measurements.

```c
struct telemetry_schedule {
    int32_t interval_ms;
    int64_t next_due_ms;
};
```

The scheduler uses monotonic uptime (`k_uptime_get()`) rather than wall-clock time. For a newly enabled group or a changed effective interval, the next deadline is set to `now + interval_ms`. An unchanged interval keeps its original deadline. After a report, the deadline is advanced by whole periods, skipping missed periods rather than generating a burst of historical reports.

![Telemetry scheduler](assets/telemetry_manager/scheduler.svg)

Conceptual thread flow (not a complete source listing):

```c
while (true) {
    config_get(CONFIG_TELEMETRY, &config, sizeof(config));
    telemetry_update_schedule(&config);
    timeout = telemetry_process();
    config_wait_changed(CONFIG_TELEMETRY, timeout);
}
```

`telemetry_process()` handles due groups and returns the timeout to the nearest next deadline, or `K_FOREVER` when every group is disabled. With runtime configuration enabled, the wait can end either because a configuration event arrives or because the next deadline is reached. Without runtime configuration, the thread sleeps until the deadline. The real implementation must handle failed configuration reads and publication errors.

This is deadline-driven scheduling, not a fixed 10 ms or 100 ms polling loop. The event-consumption behavior and live configuration changes should be verified separately on target.

## 5. Reporting timeline

![Independent report intervals](assets/telemetry_manager/timeline.svg)

For the test intervals, twelve reports are due over the first complete minute (6 GNSS, 3 sensors, 2 I/O, 1 system). At 60 seconds, four separate messages become due. The scheduler does not merge them into one JSON object. The transport must therefore be able to consume multiple successive publications without reading only the most recent channel value.

## 6. JSON message contract

The `type` field identifies the report group. Fixed-point integers avoid unnecessary floating-point formatting and make units explicit.

| Type | Fields and units |
|---|---|
| `gnss` | `latitude_e6`, `longitude_e6` (degrees × 10⁶), `altitude_mm`, `speed_mm_s`, `satellites`, `fix`, `simulated` |
| `sensors` | `temperature_mc` (millidegrees Celsius; e.g. 33813 = 33.813 °C) |
| `io` | `state` (logical I/O bitmask; current button input represented by bit 0) |
| `system` | `uptime_sec`, `app_version`, `network_state`, `tcp_state` |

Representative payloads from target logs and the browser subscriber:

```json
{"type":"gnss","latitude_e6":40876000,"longitude_e6":29234000,"altitude_mm":15000,"speed_mm_s":0,"satellites":0,"fix":false,"simulated":true}
```

```json
{"type":"sensors","temperature_mc":33813}
```

```json
{"type":"io","state":0}
```

```json
{"type":"system","uptime_sec":60,"app_version":"0.1.0","network_state":2,"tcp_state":0}
```

`network_state` values observed in the test: 0 = disconnected, 1 = connecting, 2 = ready. Numeric state fields follow their owning service enums; consumers should not assume undocumented values. Simulated coordinates are not a real position fix. The wire format is a development interface, not yet a versioned external schema.

## 7. Zbus interface

The outbound message carries its byte length and a bounded payload. The following is the contract used in the later implementation discussion:

```c
#define OUTBOUND_DATA_MAX_SIZE 256

struct outbound_data_msg {
    uint16_t len;
    char payload[OUTBOUND_DATA_MAX_SIZE];
};

ZBUS_CHAN_DECLARE(outbound_data_chan);
```

`len` excludes the terminating NUL. The encoder must reject negative return values and truncation from `snprintf()`. A 256-byte C string buffer can hold at most 255 bytes of JSON plus NUL. Transport consumers send exactly `len` bytes rather than the entire buffer.

```c
ZBUS_CHAN_DEFINE(outbound_data_chan,
                 struct outbound_data_msg,
                 NULL, NULL,
                 ZBUS_OBSERVERS_EMPTY,
                 ZBUS_MSG_INIT(0));
```

The Telemetry Manager publishes the encoded message through `zbus_chan_pub()`. The later design uses `K_NO_WAIT`; a failed publication is logged rather than retried in the scheduler. A normal Zbus channel holds the latest value. A Message Subscriber receives an independent queued copy of each successful publication, allowing it to consume consecutive reports. Queues and the shared Zbus buffer pool are finite.

`LOG_INF("Telemetry published: %s", msg.payload)` is a separate UART log. It does not transmit data to the MQTT broker and does not establish network delivery.

See [07 — MQTT Client Service](07_mqtt_service.md) for subscriber registration and transport behavior.

## 8. Verification

Target evidence from 4–5 December 2026 shows all four report types, the expected report cadence, and simultaneous operation with the HTTP server. A long-running UART capture exceeded 13 hours with periodic reports continuing. The later browser capture showed 17 MQTT messages received, including GNSS, sensors, I/O and system reports. These observations demonstrate the reporting and delivery path, but are not a proof of lossless delivery or real-time bounds.

Suggested checks using the runtime configuration shell (if enabled):

```text
config show
config set telemetry gnss_interval_ms 0
config set telemetry sensors_interval_ms 5000
config set telemetry enabled false
config set telemetry enabled true
```

Confirm that only the selected report changes cadence, that a disabled group no longer publishes, and that all groups can resume. Restore the original configuration after the test. Also test simultaneous deadlines, exhausted subscriber buffers, and loss of connectivity.

## 9. Current limits and next steps

- GNSS is simulated; add a physical GNSS provider later without changing the MQTT transport.
- No offline store-and-forward, application acknowledgement, or delivery guarantee exists in this phase.
- The subscriber pool must be sized for simultaneous reports and transport delays. Monitor allocation failures and dropped messages.
- Test runtime interval changes, all-groups-disabled wake-up, long scheduling delays and encoding boundary cases on the actual firmware.
- A future schema version, timestamps, sequence numbers and additional sensors can be introduced at the producer layer, independently of MQTT.

## 10. Documentation scope

The supplied pre-MQTT archive contains the earlier `06_telemetry.md`, a `struct outbound_data` type and a previous implementation of scheduling and data acquisition. This revision describes the later architecture from the project discussion and target logs, not a line-by-line audit of the latest checkout. The newer local source tree was not supplied in full. Confirm exact private symbol names, source paths and configuration-event semantics against the checkout before treating this as an API reference.

## References

- [Configuration Manager](03_configuration_manager.md)
- [System architecture](00_system_architecture.md)
- [Zephyr 4.3 — Zbus](https://docs.zephyrproject.org/4.3.0/services/zbus/index.html)
- [Zephyr v4.3.0 Zbus header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/zbus/zbus.h)
- [Zephyr 4.3 — Timing](https://docs.zephyrproject.org/4.3.0/kernel/services/timing/clocks.html)
