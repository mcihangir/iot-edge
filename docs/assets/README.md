# Illustration index

All SVG/PNG assets in the 6 December source archive are retained byte-for-byte. The 7 December documentation update adds four SVG diagrams for persistent configuration. Files are organized by subsystem. `historical/` subfolders contain older diagrams with superseded configuration, startup, or roadmap assumptions. The target architecture and proposed SMF drawings are conceptual, not a current implementation inventory. The numbered Markdown chapters contain the current contracts. Diagrams in the chapters may also use Mermaid; these are source text, rendered by compatible Markdown viewers.

| Folder | Content |
|---|---|
| `architecture/` | Original target system diagrams and historical roadmap |
| `networking/` | Ethernet hardware, Devicetree, network stack, DHCP |
| `logging/` | Logging architecture, filtering, deferred processing |
| `configuration_manager/` | Validation and original config architecture/build |
| `shell_interface/` | Shell architecture and command tree |
| `http_server/` | HTTP architecture, embedded resources, test topology, historical config flow |
| `telemetry_manager/` | Reporting architecture, scheduling and timeline |
| `mqtt_service/` | MQTT lifecycle, keepalive, FIFO and test topology |
| `tcp_client/` | TCP lifecycle, session processing, framing and subscriber diagrams |
| `persistent_configuration/` | Settings/NVS architecture, boot restore, save transaction, independent service records |

Return to [documentation index](../README.md).
