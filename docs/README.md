# IoT-Edge Documentation

**Baseline:** 2026-12-05 · STM32 NUCLEO-H563ZI · Zephyr v4.3.0

Start with the system architecture; use the numbered chapters for subsystem details. The next development session is persistent TCP Client with Zbus integration. Command Manager is deferred; storage is planned after TCP.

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
| [09](09_tcp_client.md) | TCP prototype and next-session design |
| [10](10_web_interface.md) | Dashboard, configuration pages and UI behavior |

## Source baseline and evidence

This revision was prepared from the eight existing Markdown documents and source files in `iot-edge(2).zip`, supplemented by `iot-edge-config-step3.zip` (JSON schema), `iot-edge-config-step4.zip` (Configuration Manager), `iot-edge-http-config-step5.zip` (HTTP handler), `iot-edge-web-dashboard-fix.zip` (three web assets) and the 5 December serial log. The user reported that the final build and operation were successful. The full project archive predates these patches. The final expanded `config_types.h`, default JSON, Shell source, synchronized UDP status descriptor and generated build `.config` were not supplied as a complete post-patch tree. Their exact final content is not inferred. The documents distinguish source-inspected behavior, historical test records, reported device behavior and proposed changes. No new firmware build or physical device tests were run during this documentation-only revision.

## Assets

Existing illustrations are preserved, grouped under `assets/architecture/`, `networking/`, `logging/`, `configuration_manager/`, `shell_interface/`, `http_server/`, `telemetry_manager/` and `mqtt_service/`. Architecture and older configuration illustrations may show historical design assumptions. Current API descriptions and Mermaid diagrams take precedence over those older illustrations. See [asset index](assets/README.md) for provenance.

The original numbered Markdown filenames (including `01_network_managment.md`) remain unchanged to avoid breaking existing references. Only the `docs/` directory is delivered; no firmware or web sources are changed.
