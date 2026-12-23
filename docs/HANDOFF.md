# IoT Edge · Connectivity release candidate · 16 December 2026

[Automatic full firmware downloads over HTTP and FTP](26_firmware_update.md)

Version 0.4.0 adds supervised automatic trials. Follow chapter 26 for the one-time
migration from 0.3.0 and use a higher version for the first automated test.

> [Digital I/O and PWM](25_peripherals.md) · Board behavior lives in `src/board_demo.c`. Run a pristine build after moving the source.

> [Command Manager](24_command_manager.md) · Send JSON to the configured MQTT subscription and read replies on the derived response topic. The existing shell is unchanged. Commands are active on the default public broker.

> **20 December 2026 · MCUboot v2.5.0** — [Build and initial flash](21_mcuboot_sysbuild.md) · [Board test and rollback](22_mcuboot_rollback.md). Chapter 22 describes the earlier v0.2.0 trial. The later UART capture reported v0.3.0 before this refactor. Keep Sysbuild enabled in Workbench and use `build/primary`.

> **19 December 2026 update** — [Current service isolation, recovery and target tests](20_service_isolation.md). This update supersedes older retry, startup and service coordination examples.

See [Wi-Fi, MQTT and FTP credentials](19_credentials.md) for the current v1 schema, shell examples, masked partial updates and verification scope.

**Scope** NUCLEO-H563ZI, Telit LE910C4-WWX, USB AT and ECM, Ethernet, IPv4, MQTT and TCP. The earlier connectivity log covers ordered shutdown and predates the zero-linger change. Final hardware acceptance remains open.

## Updating an existing application

1. Preserve local edits and use the supplied main baseline c580fbd. This documentation update assumes the working application, sysbuild.conf and startup version change are already present.
2. Merge the contents directly into applications/iot-edge. Keep the existing .git and dependency repositories. The separate [manifest patch](../patches/mcuboot/README.md) is already reflected in the tested workspace.
3. In the active Zephyr shell, run the read-only check and build from the application directory.

```powershell
python patches/dependency_patches.py verify ../..
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
```

A mismatch identifies a source difference for review. Do not force-reset your dependencies or replay patches over the working board setup. For clean checkouts see the [patch guide](../patches/README.md). Use Play for a full installation only. Follow chapter 22 for a secondary-slot test. Retain the ELF, generated configuration and UART log together.

## Delivered behavior

- [Modem Manager](16_modem_manager.md) serializes manual and automatic AT traffic, verifies SIM and packet registration, reconciles CID 1 and handles ECM activation and reattachment. It reads context DNS on session activation. Missing context DNS falls back to DHCP and is checked again during the next health check.
- [Network Manager](17_network_manager.md) keeps the active cellular path during an Ethernet DHCP attempt. A nonzero gateway and DHCP DNS are required for Ethernet to displace working cellular. Local configuration cannot establish upstream reachability. An MQTT failure alone does not switch routes.
- On a planned switch, readiness is withdrawn and the generation changes once. The old lease is retained while TCP and MQTT finish their own attempts, for up to two seconds. A physical path loss skips the wait. A stale route requests zero linger on open TCP and MQTT transports. Unsent data may be discarded.
- [MQTT](07_mqtt_service.md) handles readable data on socket closure, preserves broker rejection and reconnects on a route change. The default is HiveMQ. Saved profiles take precedence. Wi-Fi remains configuration only.

## Evidence

| Scope | Result |
|---|---|
| Linux host | GCC with ASan and UBSan. Manager suite includes 100 simulated modem sessions and 100 cellular to Ethernet and back cycles, alternating the order of TCP and MQTT cleanup. Missing gateway, missing DNS, canceled promotion, close timeout and physical loss are covered. A Linux TCP loopback test checks 50 normal closes and 50 stale-route resets. |
| MQTT host | 100 local stream socket rejection and close cycles with a simulated MQTT decoder and reconnect. Also covers invalid descriptors, combined poll flags, timeout and stale sessions. |
| Configuration | Node form tests and separate host checks of JSON, legacy restore, shell, HTTP request fragments, validation, rollback, masking and field sizes. Browser automation was unavailable. |
| Patch evidence | 14 checksums and patch syntax, 11 reconstructed Zephyr target files and one HAL file match the manifest. See [dependency evidence](../patches/HANDOFF.md). |
| Earlier board logs | HiveMQ subscription completed 406 ms after initial READY and 427 ms after modem reattachment in the 15 December capture. The 16 December capture showed 621 ms from Ethernet READY to SUBACK and 16 stale gateway errors on interface 2. The subsequent ordered-close test completed Ethernet to ECM to Ethernet with three SUBACKs but still logged eight old-interface gateway errors. The packet flags were not captured. |
| Open items | The MCUboot board test covers boot and NVS restore. Live broker delivery remains open. The private TCP endpoint previously timed out. Device publish logs alone do not establish subscriber delivery. |

## Board acceptance

- Verify `config get network`, `config get mqtt_client host`, `net iface` and `net dns`. Use a reachable TCP test server and a separate MQTT subscriber with a unique client ID. Do not send sensitive data to the public broker.
- Start on cellular, then connect Ethernet while publishing. Confirm the old lease remains through client cleanup, a single generation change, the Ethernet default and DHCP DNS, MQTT SUBACK, TCP receipt and no recurring stale gateway errors. Record any close timeout.
- Remove Ethernet and confirm ECM DHCP, CID 1 DNS, fresh sessions and receipt. Repeat with no DHCP, no gateway and no DNS on the Ethernet candidate.
- Repeat five modem power cycles. Check for USB faults, leaks and repeated reconnects. Monitor stack and packet pool headroom during a longer run.

See [automatic ECM integration](18_automatic_ecm.md) for commands. Treat the build as a hardware acceptance candidate until the checks above pass.
