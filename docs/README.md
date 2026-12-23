# IoT-Edge Documentation

> **19 December 2026 update** — [Current service isolation, recovery and target tests](20_service_isolation.md). This update supersedes older retry, startup and service coordination examples.

See [Wi-Fi, MQTT and FTP credentials](19_credentials.md) for the current v1 schema, shell examples, masked partial updates and verification scope.

**16 December 2026 · NUCLEO-H563ZI · Zephyr v4.5.0 plus local USB changes · Telit LE910C4-WWX**

Start with the [release handoff](HANDOFF.md). See the [dependency kit](../patches/README.md) for new workspaces.

Chapters 12–15 record the USB bring-up and earlier DNS investigation. Chapters 16–18 describe the current modem, route policy, DNS source and acceptance tests. The handoff distinguishes earlier board logs from the current host regression suite.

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
| [16](16_modem_manager.md) | Modem Manager, SIM, registration, AT transactions and ECM activation |
| [17](17_network_manager.md) | Network Manager, DHCP, DNS, route selection and client lifetime |
| [18](18_automatic_ecm.md) | Automatic ECM, route changes and test plan |
| [19](19_credentials.md) | Wi-Fi profiles and service credentials |
| [20](20_service_isolation.md) | Independent service recovery |
| [21](21_mcuboot_sysbuild.md) | MCUboot, Sysbuild, Flash and signing |
| [22](22_mcuboot_rollback.md) | Manual test upgrade and rollback on hardware |
| [23](23_dfu_manager.md) | Local DFU commands and board acceptance |
| [24](24_command_manager.md) | Command Manager, JSON requests and MQTT replies |
| [25](25_peripherals.md) | Digital I/O, PWM, board behavior and migration |
| [26](26_firmware_update.md) | Automatic full updates, trial supervision, error recovery and board test |

## Parallel application checks

Preserve the existing configuration, telemetry and HTTP regression coverage. Check NVS restore, HTTP JSON and web changes, TCP and MQTT telemetry receipt, GNSS type ownership, stack headroom and application resource usage after introducing network selection. Factory reset and Service State Reporting remain separate tasks.

## Assets

Existing illustrations are preserved, grouped under `assets/architecture/`, `networking/`, `logging/`, `configuration_manager/`, `shell_interface/`, `http_server/`, `telemetry_manager/` `mqtt_service/` `tcp_client/` and `persistent_configuration/`. Architecture and older configuration illustrations may show historical design assumptions. Current API descriptions and Mermaid diagrams take precedence over those older illustrations. See [asset index](assets/README.md) for provenance.

The current manager diagrams are embedded as SVG. Mermaid and Graphviz sources accompany each diagram.
