# Illustration index

[Full firmware downloads over HTTP and FTP](update/flow.dot)

All SVG/PNG assets in the 6 December source archive are retained byte-for-byte. The 7 December documentation update adds four SVG diagrams for persistent configuration. Files are organized by subsystem. `historical/` subfolders contain older diagrams with superseded configuration, startup, or roadmap assumptions. The target architecture and proposed SMF drawings are conceptual, not a current implementation inventory. The numbered Markdown chapters contain the current contracts. Diagrams in the chapters may also use Mermaid; these are source text, rendered by compatible Markdown viewers.

| Folder | Content |
|---|---|
| `peripherals/` | [Board routing](peripherals/routing.svg) · [DOT](peripherals/routing.dot) |
| `command_manager/` | [Dispatch and ownership](command_manager/flow.svg) · [DOT](command_manager/flow.dot) |
| `mcuboot/` | [Flash layout](mcuboot/layout.svg) · [Test and revert](mcuboot/rollback.svg) · Editable DOT sources alongside the SVGs |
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

## Manager diagrams

| Folder | Diagrams | Chapter |
|---|---|---|
| `modem_manager/` | Session flow and AT ownership | [16](../16_modem_manager.md) |
| `network_manager/` | Interface selection and connection generation | [17](../17_network_manager.md) |

Each SVG has a Graphviz DOT source and an equivalent Mermaid MMD source. The chapters embed the SVG so diagrams remain visible in viewers without Mermaid support. To regenerate a diagram from this directory, run the following command and keep the corresponding Mermaid source synchronized.

```sh
dot -Tsvg modem_manager/session.dot -o modem_manager/session.svg
```
