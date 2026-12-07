# IoT-Edge Documentation

**Baseline:** 2026-12-07 · STM32 NUCLEO-H563ZI · Zephyr v4.3.0

Start with the system architecture; use the numbered chapters for subsystem details. The persistent TCP Client is implemented in source. Shared data model refactoring is complete at source level; pristine target build and MCU regression tests are the next acceptance gate. Command Manager is deferred; Settings/NVS persistence passed host tests, target build, Shell save and reset/restore; power-cycle and Web checks remain pending. Factory reset is deferred. Service State Reporting is the next development topic.

| Chapter | Topic |
|---|---|
| [00](00_system_architecture.md) | Architecture, implementation status and roadmap |
| [01](01_network_managment.md) | Ethernet, Devicetree, DHCP and Network Manager |
| [02](02_logging.md) | Logging configuration and diagnostics |
| [03](03_configuration_manager.md) | Runtime configuration and validation |
| [04](04_shell_interface.md) | Serial Shell and configuration commands |
| [05](05_http_server.md) | Embedded HTTP server and REST API |
| [06](06_telemetry_manager.md) | Scheduling, reports and Zbus contract |
| [07](07_mqtt_service.md) | MQTT transport lifecycle and troubleshooting |
| [08](08_json_schema.md) | Central JSON schema and codec |
| [09](09_tcp_client.md) | Persistent TCP client lifecycle and Zbus transport |
| [10](10_web_interface.md) | Dashboard, configuration pages and UI behavior |
| [11](11_persistent_configuration.md) | Persistent configuration, Settings/NVS, boot and save policy |

## Source baseline and evidence

The previous documentation revision used `iot-edge(4).zip` and the shared-data refactoring packages (steps 1–7, including the final caller-owned GNSS `type` change). It supersedes the earlier 5 December documentation baseline. Host GNSS, telemetry and HTTP regression executables were rerun successfully; Zephyr/JSON interfaces are mocked where required. The earlier shared-data revision was not independently built on target by the documentation author. On 7 December the user successfully built and ran the persistence firmware on STM32 and supplied reset/save/restore logs (see chapter 11). These logs do not establish a full regression of the earlier refactoring. The generated build `.config` is not supplied.

The shared application declarations now reside in `include/data_types.h`. Configuration and IPC declarations remain separate. The native descriptor arrays and public schemas remain in `src/json_schema.c`; codec signatures and JSON keys are unchanged. See [08](08_json_schema.md) for the data ownership contract and [06](06_telemetry_manager.md) for the revised producer example.

## Refactoring acceptance checklist

- [ ] Independently confirm a pristine build on `nucleo_h563zi` (successful persistence target build reported).
- [ ] HTTP status, GNSS and system info return valid JSON.
- [ ] All four telemetry types arrive over TCP and MQTT with unchanged keys and units.
- [ ] Runtime configuration GET/PUT and shell commands still work.
- [ ] Confirm the GNSS getter preserves caller-owned `type` and no old duplicate model is referenced.
- [ ] Record measured stack/RAM usage if optimization is required.

## Assets

Existing illustrations are preserved, grouped under `assets/architecture/`, `networking/`, `logging/`, `configuration_manager/`, `shell_interface/`, `http_server/`, `telemetry_manager/` `mqtt_service/` `tcp_client/` and `persistent_configuration/`. Architecture and older configuration illustrations may show historical design assumptions. Current API descriptions and Mermaid diagrams take precedence over those older illustrations. See [asset index](assets/README.md) for provenance.

The original numbered Markdown filenames (including `01_network_managment.md`) remain unchanged to avoid breaking existing references. The persistence revision uses `iot-edge(5).zip` and updates the configuration manager and build settings. Web sources and JSON descriptors are unchanged. See chapter 11 for current host and target test scope, including the later storage logging update supplied in chat.
