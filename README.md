# IoT Edge

[0.4.0 · automatic HTTP and FTP firmware updates, migration and rollback](docs/26_firmware_update.md)

> [Digital I/O and PWM](docs/25_peripherals.md) · Board behavior lives in `src/board_demo.c`. Run a pristine build after moving the source.

> [Command Manager](docs/24_command_manager.md) · Send JSON to the configured MQTT subscription and read replies on the derived response topic. The existing shell is unchanged. Commands are active on the default public broker.

> **20 December 2026 · MCUboot v2.5.0** — [Build and initial flash](docs/21_mcuboot_sysbuild.md) · [Board test and rollback](docs/22_mcuboot_rollback.md). Chapter 22 describes the earlier v0.2.0 trial. The later UART capture reported v0.3.0 before this refactor. Keep Sysbuild enabled in Workbench and use `build/primary`.

Zephyr application for STM32 NUCLEO-H563ZI and Telit LE910C4-WWX. The application selects between wired Ethernet and USB CDC-ECM. The modem worker owns AT transactions and manages CID 1. TCP and MQTT keep their threads and rebuild sockets after route changes.

## Install and verify

Start with [release notes and acceptance criteria](docs/HANDOFF.md). For the existing patched Windows workspace, copy the application overlay into `applications/iot-edge`, preserving its directory structure. Run from that application directory in the activated Zephyr environment.

```powershell
python patches/dependency_patches.py verify ../..
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
```

For new dependency checkouts read the [patch instructions](patches/README.md) first. The complete repository includes application sources and dependency patches. The SDK and upstream repositories are separate. The historical `usb-lifecycle-analysis/` directory contains reference snapshots excluded from the build. Never copy those files over the live drivers.

## Configuration update

See [Wi-Fi profiles and service credentials](docs/19_credentials.md) for the six new v1 fields, password handling, host tests and target checklist.

## Operation

- Ethernet has priority 1 and cellular has priority 3. Wi-Fi has a reserved configuration entry with no active driver in this application.
- The default cellular profile uses APN `internet` and no credentials. Cellular can start automatically, including while roaming. Verify the saved profile and billing conditions before powering the modem.
- NVS settings override [firmware defaults](config/default_config.json). The default MQTT endpoint is `broker.hivemq.com:1883`. Use a distinct client ID per board. HTTP and MQTT use cleartext development transports. Use test data on a trusted network.
- Zbus distributes telemetry to independent clients. The application includes local web and shell configuration, TCP, MQTT, simulated GNSS and board I/O.

[Documentation](docs/README.md) · [Modem](docs/16_modem_manager.md) · [Network](docs/17_network_manager.md) · [MQTT](docs/07_mqtt_service.md) · [Tests](docs/18_automatic_ecm.md)

## Author

Mehmet Cihangir
