# IoT Edge — System Architecture

**Project:** IoT-Edge · Zephyr v4.5.0 + local USB host series · STM32 NUCLEO-H563ZI  
**Revision:** USB host and cellular lifecycle  
**Date:** 2026-12-16

## 1. Purpose and scope

IoT-Edge is a modular embedded connectivity platform and a practical Zephyr learning project. It acquires device data, publishes telemetry and exposes a local web configuration interface. The current baseline includes onboard Ethernet and USB CDC-ECM over IPv4, a persistent configuration manager (RAM snapshots and Settings/NVS), HTTP server, MQTT client and persistent TCP client. Keep hardware acquisition, data representation, configuration and transport independent. See [documentation index](README.md) for source provenance and test scope.

### Firmware startup

On reset MCUboot checks the image and swap state before entering the Zephyr application in Slot 0. Sysbuild produces both images. The application restores its separate Settings/NVS records. The [build profile](21_mcuboot_sysbuild.md) and [hardware trial](22_mcuboot_rollback.md) cover this path. The [DFU Manager](23_dfu_manager.md) controls staged upgrades. The [Command Manager](24_command_manager.md) accepts JSON over MQTT. One command worker dispatches requests. Only the MQTT worker publishes replies. The [firmware update worker](26_firmware_update.md) streams HTTP or FTP files to Slot 1 and supervises automatic trials on the same worker.

## 2. Current architecture

```mermaid
flowchart TD
  WEB[Browser dashboard] <-->|HTTP GET / PUT| HTTP[HTTP Server]
  SHELL[UART shell] <--> CFG[Configuration Manager]
  HTTP <--> CFG
  DEFAULT[Embedded default JSON] --> CFG
  CFG <--> STORAGE[Settings / NVS]
  CFG -->|snapshot / events| TM[Telemetry Manager]
  CFG -->|snapshot / events| MQTT[MQTT Client]
  CFG -->|snapshot / events| TCP[TCP Client]
  GNSS[Simulated GNSS] --> TM
  SENSOR[Temperature provider] --> TM
  IO[Digital inputs] --> TM
  SYS[System and service states] --> TM
  MODEL[Shared data_types.h] -. types .-> TM
  MODEL -. types .-> HTTP
  MODEL -. types .-> JSON[Central JSON Schema]
  TM --> JSON
  HTTP --> JSON
  CFG --> JSON
  JSON -->|encoded telemetry via producer| BUS[outbound_data_chan]
  BUS --> MQTT
  BUS --> TCP
  MQTT --> NET[Zephyr sockets / Network Manager]
  HTTP --> NET
  TCP --> NET
  NET --> ETH[Onboard Ethernet]
  NET --> ECM[USB CDC-ECM]
  MM -->|ECM status and CID 1 DNS| NET
  SHELL --> MM[Modem Manager and AT Client]
  MM --> PIPE[Modem Pipe and UART backend]
  PIPE --> VS[Vendor Serial]
  VS --> USB[USB Host and STM32 UHC]
  ECM --> USB
  USB --> TELIT[Telit modem]
```

The JSON module is a synchronous codec, not a thread or a publisher; the Telemetry Manager owns publication. MQTT owns the broker session. HTTP reads providers directly for its dashboard responses. It does not consume the telemetry queue. TCP also owns its persistent socket and independently consumes encoded telemetry. Shared models in `data_types.h` are C declarations, not a global data store; both Telemetry and HTTP use the same GNSS model and central descriptor.

## 3. Design principles

- Use cohesive modules and narrow public C interfaces. Keep socket ownership inside each transport.
- Separate Devicetree (hardware), Kconfig/CMake (compiled features), and JSON (runtime behavior).
- Use fixed-capacity buffers, bounded waits, explicit ownership, error reporting and measured stack sizes.
- Prefer simple loops and native Zephyr APIs; introduce SMF or extra worker threads only when they solve a demonstrated problem.
- Do not equate a configuration schema with an implemented service, nor a successful local send with remote delivery.

## 4. Module inventory

| Component | Current behavior | Next work |
|---|---|---|
| Network Manager | Ethernet and ECM priority, DHCP, DNS and route generation | Verify ordered handover on target |
| Device providers | Digital I/O, PWM output, MCU temperature, simulated GNSS, system info | Physical GNSS, more sensors, DMA |
| Configuration Manager | Embedded defaults, validated RAM snapshots, field/JSON updates, events, per-service persistence | Remaining persistence acceptance; factory reset deferred |
| JSON Schema | Single shared application models, native descriptors and generic encode/decode | Boundary and schema compatibility tests |
| Telemetry Manager | Four independent reporting periods; Zbus publication | Runtime scheduling stress tests |
| MQTT Client | MQTT 3.1.1, session guards, QoS 0, runtime updates, reconnect | External delivery and closure regression |
| TCP Client | Persistent IPv4 session, reconnect, Zbus subscriber and newline framing | Target regression and receive parser |
| HTTP Server | Embedded UI, status, GNSS, system info, service configuration endpoints | Concurrency/security/resource tests |
| HTTP and FTP clients | On-demand full-image downloads | Board acceptance |
| TCP Server / UDP | Configuration contract only | Implement transport services |
| Modem Manager | USB hot-plug, serialized AT, SIM, registration, CID 1 and ECM | Extended power-cycle testing |
| USB cellular data | CDC-ECM, automatic selection, context DNS with DHCP fallback | Long-duration traffic checks |
| Command Manager | Static FIFO and worker | GPIO, downloads, staged trial and reset. SMF remains deferred. |

## 5. Configuration and IPC

`config_init()` parses embedded defaults into `app_config`. Runtime updates operate on validated RAM snapshots under a mutex. Service-specific change bits wake consumers; events coalesce and are not a multi-consumer broadcast. Telemetry and MQTT already use the events in different lifecycle phases. TCP reads fresh configuration before each connection and checks configuration events during connection and active session. Reboot loads embedded defaults and overlays available valid service JSON records from Settings/NVS. Changed updates are saved before the RAM commit. See [Persistent Configuration](11_persistent_configuration.md). See [Configuration Manager](03_configuration_manager.md) and [JSON Schema](08_json_schema.md).

The outbound Zbus channel carries bounded encoded JSON messages. Message Subscribers receive queued copies, unlike ordinary subscribers that read the latest channel value. MQTT and TCP enable their respective subscribers only when their sessions are ready and discard queued data on disconnect. No offline queue or guaranteed delivery is provided. See [Telemetry Manager](06_telemetry_manager.md) and [MQTT service](07_mqtt_service.md).

## 6. Startup and execution

`main()` initializes configuration, Network Manager, HTTP Server, TCP Client, digital I/O, board demonstrations, Telemetry Manager, MQTT Client and Modem Manager. The [board threads](25_peripherals.md) start explicitly after digital I/O setup. HTTP startup does not require DHCP to have finished. MQTT waits for network readiness; the telemetry producer can run without Internet access. There is no separate System Manager or Configuration Manager worker thread in the current implementation.

| Context | Responsibility |
|---|---|
| Main | Initialization and startup error handling |
| Modem worker | Own host startup, wait for Vendor Serial and drain the AT pipe |
| Network management callbacks | Record link events and schedule selection in one work item |
| Telemetry thread | Deadline-driven report generation |
| MQTT thread | Own MQTT session and subscriber queue |
| TCP thread | Persistent socket lifecycle and independent subscriber queue |
| Zephyr HTTP server | Static resources and API callbacks |
| Digital demo | Input event wait with a periodic deadline |
| Optional PWM ramp | Three-millisecond duty steps |
| Command worker | JSON validation, dispatch and reply callbacks |

See `prj.conf`, Kconfig and generated build `.config` for actual thread and resource budgets.

## 7. Source organization

```text
iot-edge/
  boards/
  config/default_config.json
  include/
    data_types.h
    config_types.h
    json_schema.h
  src/
    main.c
    json_schema.c
    config_manager/config_manager.c
    config_manager/config_storage.c
    config_manager/config_storage.h
    ipc/app_zbus.c
    network/network_manager.c
    peripherals/io.c
    peripherals/pwm.c
    board_demo.c
    command/command_manager.c
    sensors/
    services/http/http_server.c
    services/mqtt/mqtt_client.c
    services/tcp/tcp_client.c
    shell/shell_config.c
    system/system_info.c
    telemetry/telemetry_manager.c
    connectivity/cellular/modem_manager.c
    connectivity/cellular/at_client.c
    shell/shell_modem.c
  docs/
  CMakeLists.txt
  Kconfig
  prj.conf
```

The embedded browser assets are generated into gzip include files at build time. See [HTTP Server](05_http_server.md) for the resource contract.

## 8. Development roadmap

| Sequence | Topic | Status |
|---|---|---|
| 1 | Ethernet, logging, configuration, JSON, shell | Implemented |
| 2 | HTTP dashboard and runtime API | Implemented; latest build reported working |
| 3 | Telemetry scheduling, Zbus and MQTT | Target publication demonstrated |
| 4 | TCP Client persistent connection | Implemented in source; target regression pending |
| 5 | Zephyr Settings / NVS | Implemented; host simulation, target build, Shell save and reset/restore passed; power-cycle / Web checks pending |
| 6 | Service state reporting | Planned |
| 7 | TCP Server / UDP | Configuration ready, transport pending |
| 8 | Command Manager | Implemented, target verification pending |
| 9 | SMF / UART DMA | Planned learning topics |
| 10 | USB Host and multiple interfaces | Ethernet and cellular implemented. Wi-Fi policy only |
| 11 | Security, watchdog, diagnostics, FOTA | Automatic full FOTA in source. Field hardening pending |

See [TCP Client](09_tcp_client.md) for the implemented lifecycle and [JSON Schema](08_json_schema.md) for the shared model refactoring. See [Modem Manager](16_modem_manager.md) and [Network Manager](17_network_manager.md) for current behavior. Finish outstanding persistence acceptance checks separately. Factory reset is deferred by project decision.

## 9. Target architecture and historical illustrations

The original architecture illustrations describe the longer-term design. They are preserved here for reference, **not** as implementation status or current API contracts.

![Original target architecture](assets/architecture/system_architecture.svg)

![Future multiple interfaces](assets/architecture/network_interfaces.svg)

![Proposed client state machine](assets/architecture/service_state_machine.svg)

Other original diagrams (startup, threads, configuration lifecycle, IPC and old roadmap) remain under `assets/architecture/`. Their earlier storage and session assumptions are superseded by this document.

## 10. Security and verification

HTTP and device-side MQTT are development interfaces without demonstrated authentication or TLS. Do not expose them to untrusted networks. No secure persistent secret storage, update mechanism, guaranteed delivery or production readiness is claimed. Recheck HTTP concurrent requests, event wake-up behavior, all-service configuration updates, buffer exhaustion, stack high-water marks and network interruption before expanding the system.
