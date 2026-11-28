# IoT Edge — System Architecture

**Document:** 00_system_architecture  
**Revision:** 0.3 — Illustrated architecture and development roadmap  
**Date:** 2026-11-28  
**Target:** Zephyr RTOS v4.3.0 / STM32 NUCLEO-H563ZI

## 1. Purpose and scope

IoT Edge is a modular embedded connectivity platform for acquiring device data, exchanging information with remote systems, and controlling device functions through configurable network services. It is intended to be a reusable application architecture rather than a collection of isolated protocol demonstrations.

The platform shall support independent communication services, multiple network interfaces, persistent and remotely editable configuration, event-driven internal communication, and explicit service lifecycle management. Hardware-specific functionality shall remain behind device services and Zephyr driver interfaces.

This document describes the target architecture, not a claim that all components have been implemented or tested.

## 2. System overview

![Target system architecture](assets/system_architecture.svg)

Solid arrows represent conceptual interactions; dashed arrows highlight protocol data paths or optional remote interactions. Zbus is a control/event mechanism, not a mandatory transport for network payloads.

| Component | Responsibility |
| --- | --- |
| Network Manager | Interface readiness, IP configuration, connectivity events and interface selection policy |
| Configuration Manager | Factory defaults, persistent overrides, validation, active configuration and update coordination |
| System Manager | Startup sequencing, service lifecycle, health and recovery policy |
| Communication services | TCP client/server, MQTT client, HTTP client/server and FTP functionality |
| Device services | Sensor acquisition, PWM, GPIO and other hardware-facing functions |
| IPC | Typed events, commands, telemetry and service coordination |
| Zephyr platform | Kernel, scheduling, networking, drivers, storage and logging |

## 3. Design principles

- Separate responsibilities into cohesive C/H modules with explicit public interfaces.
- Give independent blocking protocol services their own execution contexts; use workqueues or shared workers for short bounded tasks where appropriate.
- Avoid direct dependencies between unrelated services. Publish state and commands through defined IPC contracts.
- Separate build-time capabilities from runtime operating parameters.
- Keep network and hardware abstractions independent of application protocols.
- Use bounded memory, finite timeouts, controlled retries and observable error handling.

## 4. Network management

![Multi-interface networking](assets/network_interfaces.svg)

Ethernet is the initial interface. Wi-Fi and cellular PPP are planned extensions. The names eth0, wlan0 and ppp0 are conceptual labels, not guaranteed Zephyr interface identifiers.

The Network Manager shall track readiness per interface. Ethernet and Wi-Fi may use independent DHCP clients or static addressing; PPP obtains IP parameters through its own negotiation. Link readiness, IP address availability and remote endpoint reachability are distinct conditions.

A default interface is a routing preference, not proof of connectivity or a guarantee that all sockets use it. Explicit interface selection and failover behavior shall be verified against Zephyr routing and socket capabilities. Existing connections may need to be recreated when the selected path changes.

Network event callback initialization prepares the callback object and event mask; registration attaches it to the network management subsystem. Initial state shall also be checked so that events occurring before registration do not leave the application with stale state.

See `ethernet.md` for hardware and driver configuration. Detailed Network Manager API and policy belong in `network_management.md` (when available in the repository).

## 5. Communication services

| Service | Typical runtime parameters | Responsibilities |
| --- | --- | --- |
| TCP client | Enabled, host, port, retry interval, timeout | Connect, exchange data, detect disconnect, reconnect |
| TCP server | Enabled, bind address, port, client limit | Listen, accept, manage sessions |
| MQTT client | Broker, port, client ID, topics, QoS, keepalive, retry | Publish telemetry, subscribe to commands, reconnect |
| HTTP client | Base URL, timeout, retry, TLS policy | Request/response communication |
| HTTP server | Bind address, port, access policy | Local API and web configurator |
| FTP service | Endpoint, port, transfer mode, timeout | File transfer; client/server scope to be finalized |

Each service shall own its sockets and connection state. Configuration changes shall be delivered to the owner rather than modifying live socket state from another thread. Plain FTP is unsuitable for sensitive production transfers; secure transfer requirements must be decided separately.

## 6. Configuration management

![Configuration lifecycle](assets/configuration_lifecycle.svg)

### 6.1 Build-time versus runtime

Kconfig and CMake select compiled capabilities. Devicetree describes hardware. Runtime configuration controls the behavior of compiled services without rebuilding firmware. A runtime setting cannot enable functionality omitted from the build.

### 6.2 Configuration layers

1. Factory defaults embedded in firmware.
2. Persistent custom configuration stored on the device.
3. Validated active configuration consumed by services.

If no valid custom configuration exists, factory defaults shall provide a deterministic baseline. Partial overrides shall follow a documented merge policy. Invalid or incompatible configuration shall not silently replace the last known good configuration.

LittleFS with a versioned JSON document is the proposed initial implementation; storage partitioning, filesystem support and memory cost must be validated. Zephyr Settings with a suitable backend remains an alternative, not an additional mandatory storage layer.

Illustrative configuration (not a finalized schema):

```json
{
  "schema_version": 1,
  "tcp_client": {"enabled": true, "host": "example.net", "port": 9000, "retry_ms": 5000},
  "mqtt": {"enabled": false, "host": "broker.example.net", "port": 8883, "publish_topic": "iot-edge/telemetry", "subscribe_topic": "iot-edge/command", "keepalive_s": 60},
  "http_server": {"enabled": true, "port": 8080}
}
```

Example endpoints are placeholders. Credentials shall not be stored in publicly readable configuration or logged.

### 6.3 Remote configurator

![Remote configuration update flow](assets/remote_configuration.svg)

Conceptual transaction: exact staging, commit and rollback semantics require power-loss testing.

The HTTP server is intended to host a browser-based IoT Edge Configurator and a configuration API. Proposed operations include reading redacted configuration, submitting a candidate, applying validated changes and restoring factory defaults. API paths such as `GET /api/config` and `PUT /api/config` are provisional.

The Configuration Manager shall validate types, ranges, cross-field constraints and schema versions. Updates shall be serialized, coordinated with service owners and committed using a power-loss-aware persistence strategy. Failed updates shall preserve or restore the last known good state. Network changes that could disconnect the configurator require an explicit recovery mechanism, such as a confirmation timeout or local recovery interface.

## 7. IPC and state management

![IPC and Zbus architecture](assets/ipc_zbus.svg)

Illustrative typed channels; arrows show logical publisher-to-consumer flow.

Use Zbus for typed publish/subscribe state and event distribution. Use `k_msgq` or FIFO where queued delivery and ownership semantics are needed, and semaphores/mutexes for synchronization. Define delivery guarantees, queue capacity and overflow policy per message type; do not assume every Zbus subscriber receives every intermediate value.

Suggested channels include network state, configuration revision, temperature telemetry, PWM commands and service status. Large payloads should use bounded buffers with explicit ownership rather than being copied through every event channel.

Zephyr SMF is the proposed framework for explicit service and system state machines. A typical client lifecycle is DISABLED → WAIT_NETWORK → CONNECTING → ONLINE → BACKOFF. Configuration updates, network loss and stop requests shall trigger defined transitions. The System Manager coordinates lifecycle policy; protocol threads own their connection state.

![Proposed client state machine](assets/service_state_machine.svg)

The diagram shows representative transitions, not an exhaustive SMF transition table. Stop and configuration events must be handled in every applicable state.

## 8. Execution and startup

![Thread and execution architecture](assets/thread_architecture.svg)

Execution contexts are conceptual; final thread count and resource budgets remain open.

| Context | Intended role |
| --- | --- |
| Main / system manager | Initialize dependencies and supervise lifecycle |
| Network manager | Process interface events and publish readiness |
| Protocol threads | Blocking socket operations and independent service loops |
| Device worker | Periodic sensor acquisition and bounded hardware operations |
| Configuration worker | Validate, apply and persist configuration changes |

![System startup sequence](assets/system_startup.svg)

Startup sequence: initialize logging and device/storage dependencies; load and validate configuration; initialize IPC and register network events; start configured interfaces; start enabled services according to their dependencies. A local server may start before external Internet connectivity exists if its bind requirements are satisfied.

Thread priorities, stack sizes and queue depths shall be measured rather than fixed prematurely. Avoid blocking network callbacks and holding shared locks across socket or flash operations.

## 9. Observability, security and reliability

Use Zephyr logging (`LOG_MODULE_REGISTER`, `LOG_INF`, `LOG_DBG`, `LOG_WRN`, `LOG_ERR`) with build profiles and per-module filtering instead of scattered unconditional debug prints. Production logging shall avoid secrets and sensitive payloads.

Remote configuration requires authentication, authorization, protected transport and input validation before deployment. TLS credentials and trust anchors require a defined provisioning strategy. Watchdog supervision, bounded retries with backoff, resource monitoring, recovery after network loss, and power-loss-safe configuration updates shall be validated. OTA and secure boot are future architecture topics, not implemented capabilities.

## 10. Proposed source organization

```text
iot-edge/
├── CMakeLists.txt
├── Kconfig
├── prj.conf
├── conf/
├── src/
│   ├── main.c
│   ├── network_manager.c
│   ├── config_manager.c
│   ├── system_manager.c
│   ├── app_zbus.c
│   ├── tcp_client.c
│   ├── tcp_server.c
│   ├── mqtt_client.c
│   ├── http_client.c
│   ├── http_server.c
│   └── ftp_service.c
├── include/
├── boards/
└── docs/
    ├── 00_system_architecture.md
    ├── ethernet.md
    ├── network_management.md
    └── assets/
```

This is a proposed organization, not an inventory of the current repository. New C source files should include a concise filename, purpose, creation date and SPDX license header using the actual project license.

## 11. Development roadmap

![Development roadmap and session status](assets/development_roadmap.svg)

Status baseline: 2026-11-28. This table is the master session tracker. Update it after each subsystem session; status reflects reported progress, not independently verified hardware tests.

| No | Session | Scope | Status |
| --- | --- | --- | --- |
| 01 | Zephyr Network Management | Ethernet, DHCP, DNS, Network Manager | V1 complete |
| 02 | Zephyr Logging | Logging, filtering, debug/release | Next |
| 03 | IoT-Edge Configuration Manager | JSON, default config, runtime config | Planned |
| 04 | Zephyr Flash & Storage | Flash partitions, NVS, Settings, LittleFS | Planned |
| 05 | Zephyr TCP Client & Server | BSD sockets, send/recv, reconnect | Started |
| 06 | Zephyr HTTP Client & Server | HTTP, REST API, web server | Planned |
| 07 | IoT-Edge Configurator | HTML, CSS, JS, Web UI | Planned |
| 08 | Zephyr MQTT | Publish/subscribe, telemetry | Planned |
| 09 | Zephyr FTP | File transfer | Planned |
| 10 | Zephyr IPC & Zbus | Inter-thread communication | Planned |
| 11 | Zephyr SMF | State machine architecture | Planned |
| 12 | Zephyr Cellular Networking | PPP, USB Host, LTE/5G | Planned |
| 13 | IoT-Edge Security | TLS, authentication, certificates | Planned |

**Next session:** Zephyr Logging. Replace application `printk` diagnostics with module-based logging; verify filtering, UART backend, and debug/release profiles.

The session order is a working plan, not a strict dependency graph. Define configuration and IPC contracts early; persistence depends on storage, the web configurator depends on HTTP and configuration APIs, and security must be considered before exposing remote management. TCP work already started may resume after logging and configuration foundations.

### 11.1 Session completion checklist

- [ ] Study Zephyr subsystem and APIs.
- [ ] Define module architecture and interfaces.
- [ ] Integrate Kconfig and CMake.
- [ ] Implement C/H sources with standard file headers.
- [ ] Test on STM32 NUCLEO-H563ZI.
- [ ] Prepare subsystem Markdown documentation and SVG assets.
- [ ] Commit using Conventional Commits.
- [ ] Update this roadmap and affected architecture decisions.

## 12. Architecture decisions to finalize

- Configuration schema, storage backend and flash partition layout.
- Service restart versus hot reload policy and rollback semantics.
- IPC delivery guarantees, thread budgets and network failover policy.
- FTP scope and secure transfer protocol; authentication and credential provisioning.
- Wi-Fi hardware, cellular modem transport (UART PPP or future USB host), OTA and watchdog strategy.

## 13. Documentation policy

This document is the system-level reference. Detailed subsystem design, APIs, Kconfig settings, implementation examples and verification procedures belong in separate technical documents. Store reusable diagrams in `docs/assets/` and reference them using relative paths. Preserve existing documentation and assets when adding new files.
