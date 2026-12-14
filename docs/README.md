# IoT-Edge Documentation

**14 December 2026 · NUCLEO-H563ZI · Zephyr v4.5.0 plus local USB changes · Telit LE910C4-WWX**

Read the [Turkish handoff](HANDOFF.md) first for the next development session. For a new workspace use the companion patches archive and its README. The application remains a separate Git checkout.

The last SIM-free run reached 15 USB detections and 14 removals without a recorded Bus Fault. Cold modem restart can still leave DNS unanswered with a valid DHCP lease. Active traffic after the final driver changes remains unverified. Chapters 12–15 describe what was implemented and observed. Chapter 16 describes future behavior.

Older subsystem chapters and images retain historical examples from the 4.3 migration. Use the current source and generated build configuration for exact values.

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
| [12](12_usb_host.md) | STM32 controller, HAL, interrupt guards and dependency history |
| [13](13_cellular_modem_integration.md) | Telit USB composition, AT and Ethernet data paths |
| [14](14_network_config.md) | Stored priority and enable flags |
| [15](15_usb_validation.md) | Fault evidence, run-by-run validation, DNS and acceptance checks |
| [16](16_manager_roadmap.md) | Proposed interface selection, DHCP, session ownership and modem checks |

## Parallel application checks

Preserve the existing configuration, telemetry and HTTP regression coverage. Check NVS restore, HTTP JSON and web changes, TCP and MQTT telemetry receipt, GNSS type ownership, stack headroom and application resource usage after introducing network selection. Factory reset and Service State Reporting remain separate tasks.

## Assets

Existing illustrations are preserved, grouped under `assets/architecture/`, `networking/`, `logging/`, `configuration_manager/`, `shell_interface/`, `http_server/`, `telemetry_manager/` `mqtt_service/` `tcp_client/` and `persistent_configuration/`. Architecture and older configuration illustrations may show historical design assumptions. Current API descriptions and Mermaid diagrams take precedence over those older illustrations. See [asset index](assets/README.md) for provenance.

The original chapter filenames are retained. The updated text supersedes earlier startup and ownership diagrams.
