# 13 — Cellular Modem Integration

**Project:** IoT-Edge · STM32 NUCLEO-H563ZI · Telit LE910C4-WWX · Zephyr v4.5.0  
**Updated:** 2026-12-14  
**Status:** Manual USB AT and native CDC-ECM IP connectivity implemented. Automatic cellular network selection and full end-to-end regression remain open.

## 1. Architecture and integrated dependencies

| Layer | Source | Responsibility |
|---|---|---|
| USB Host Stack | Native Zephyr v4.5.0 | Enumeration, configuration, class matching, transfer management |
| STM32 UHC | PR #125381, local `fc5c4f7767c` | USB_DRD_FS controller operations |
| STM32 HAL HCD | Existing `hal_stm32` `c9550199`, local DATA PID and channel guards | Low-level USB transfer execution |
| Vendor Serial | PR #99173, local `fc5c4f7767c` plus Telit adaptations | Virtual asynchronous UART `usbh_vs_0` |
| CDC-ECM | PR #100289, three local cherry-picks plus Telit adaptations | Native Ethernet `net_if` over USB |
| Modem subsystem | Zephyr Modem Pipe and modified async UART backend | Asynchronous AT transport abstraction |
| Network subsystem | Native Zephyr networking | Ethernet, IPv4, DHCP, DNS, TCP, UDP and sockets |
| IoT-Edge | Application code | Modem lifecycle, shell, telemetry and services |

Full revision history and hardware details: [12 — USB Host](12_usb_host.md).

![Cellular architecture](assets/cellular_modem_integration/architecture.svg)

There are two independent logical paths on the same USB device:

- **Control plane:** Shell → Modem Manager → AT Client → Modem Pipe → UART backend → Vendor Serial → Telit AT interface.
- **Data plane:** TCP/MQTT/HTTP/socket services → Zephyr network stack → CDC-ECM Ethernet interface → Telit modem → cellular network.

ECM traffic does not pass through the AT Client or the Modem Pipe. The application does not implement a separate cellular TCP/IP stack and does not need PPP or modem-specific TCP socket AT commands for this data path.

## 2. Telit USB composition and class ownership

The tested modem is LE910C4-WWX with ThreadX firmware `M0F.503008`. The development session observed `#USBCFG: 0,1` (PID `1031`) and `#USBCFG: 1,1` (PID `1033`). The latter is the ECM composition used here. Do not change to an unrelated USB mode merely to enable networking.

| Interface (PID 1033) | Class/subclass/protocol | Function | Endpoints / ownership |
|---|---|---|---|
| 0 | FF/FF/30 | DIAG | Not claimed by our AT path |
| 1 | FF/FF/FF | Primary AT | Interrupt IN `0x82`, bulk IN `0x83`, bulk OUT `0x02`; Vendor Serial |
| 2 | FF/FE/FF | Secondary modem port | Interrupt IN `0x84`, bulk IN `0x85`, bulk OUT `0x03`; not claimed |
| 3 | 02/06/00 | ECM communication | Interrupt IN `0x86`; CDC-ECM notifications |
| 4 | 0A/00/00 (data class; verify exact subclass/protocol on other firmware) | ECM data | Alt 0 inactive; alt 1 bulk IN `0x87`, OUT `0x04`, MPS 64 |

The ECM IAD groups interfaces 3 and 4 and reports class/subclass/protocol `02/00/00` instead of the standard ECM subclass `06` at IAD level. Interface 3 itself advertises ECM subclass `06`. Device VID is `0x1BC7`. Endpoint discovery remains descriptor-driven.

![Telit USB interfaces](assets/usb_host/telit_interfaces.svg)

## 3. Application source layout and build

```text
include/
├── at_client.h
└── modem_manager.h
src/
├── connectivity/cellular/
│   ├── modem_manager.c
│   └── at_client.c
├── shell/shell_modem.c
├── network/network_manager.c
└── main.c
```

`CONFIG_APP_MODEM_MANAGER` builds the lifecycle and AT code. Shell integration is conditional on `CONFIG_SHELL`; the direct AT alias wrapper also requires `CONFIG_SHELL_ALIASES`. The application invokes `modem_manager_init()` conditionally from `main()` and continues initializing normal services without waiting for USB enumeration.

Relevant configuration (not a replacement for the full `prj.conf`):

```ini
CONFIG_APP_MODEM_MANAGER=y
CONFIG_USB_HOST_STACK=y
CONFIG_USBH_VENDOR_SERIAL=y
CONFIG_MODEM_MODULES=y
CONFIG_MODEM_PIPE=y
CONFIG_MODEM_BACKEND_UART=y
CONFIG_MODEM_BACKEND_UART_ASYNC=y
CONFIG_UART_ASYNC_API=y
CONFIG_SHELL=y
CONFIG_SHELL_ALIASES=y
CONFIG_USBH_CDC_ECM_CLASS=y
CONFIG_USBH_CDC_ECM_INSTANCES_COUNT=1
CONFIG_USBH_CDC_ECM_RX_PIPELINE_DEPTH=1
CONFIG_USBH_CDC_ECM_TX_PIPELINE_DEPTH=1
CONFIG_NET_IF_MAX_IPV4_COUNT=2
CONFIG_NET_PKT_RX_COUNT=16
CONFIG_NET_BUF_RX_COUNT=128
CONFIG_USBH_LOG_LEVEL_INF=y
CONFIG_USBH_CDC_ECM_LOG_LEVEL_INF=y
```

The reviewed configuration uses 128-byte fixed network buffer fragments (generated `.config`), not 128-byte Ethernet frames. The network stack can chain fragments to form a full packet.

## 4. Modem Manager and AT Client

### 4.1. Lifecycle

The worker owns one host startup and a sequence of pipe sessions.

| Phase | Implementation |
|---|---|
| Bind | Look up `usbh_vs_0` and check the controller. Initialize the UART backend and attach the pipe once. |
| Start | Initialize USB Host, accept an existing initialization and retry failed enable attempts every 500 ms. Binding, backend or host-init failure exits the worker and clears the started flag. |
| Wait | Block in `usbh_vs_wait_ready()`. Open the pipe under the modem session lock. |
| Receive | Drain pending RX after a semaphore wake. A pipe close clears the receiver and wakes the worker. |
| Reopen | Delay 500 ms and return to waiting, including after RX failure. Ordinary unplug leaves the USB host running. |

The worker is preemptive priority 7 with a 3072-byte stack. UART backend RX is 1024 bytes (raised from 128 to accommodate longer responses); TX is 128 bytes. The AT Client uses separate 128-byte command and receive chunks. These are current configured values, not minimum proven capacities.

The pipe's OPENED/CLOSED state is tracked atomically. `modem_manager_is_ready()` means the AT pipe is open; it does not imply SIM readiness, cellular registration, APN activation, ECM carrier or Internet connectivity. Host controller readiness likewise does not imply a modem is physically attached.

### 4.2. Manual AT path

![Manual AT sequence](assets/cellular_modem_integration/at_sequence.svg)

`at_client_send()` validates the command, rejects CR/LF within the command, accepts at most 127 bytes, appends one CR and calls `modem_pipe_transmit()` once. A non-waiting mutex protects submission; a spinlock protects the callback/context pair. Short writes return an error and are not blindly retransmitted. Submission success is not a final modem `OK`.

The pipe event callback updates readiness, clears stale receiver state on closure and wakes the worker. The modem worker waits without busy polling, drains available bytes, and invokes the receive callback outside the spinlock. The shell assembles response lines in a 256-byte buffer and prints long lines in chunks. The implementation retains one receiver and serializes submission. A later accepted command can replace that receiver before a final response arrives. There is no full AT transaction parser, final-result timeout, automatic command retry or URC dispatcher. The last receiver can also display subsequent unsolicited data.

### 4.3. Direct AT syntax

![Shell routing](assets/cellular_modem_integration/shell_routing.svg)

The existing shell remains in control of the console. `shell_modem.c` registers a raw-argument `modem` command. The GNU linker option `-Wl,--wrap=z_shell_expand_alias` routes uppercase lines beginning with `AT` by prepending `modem ` before normal dispatch. Nonmatching input is passed to the original alias function. The wrapper checks command-buffer capacity and does not require editing Zephyr shell core files.

```text
uart:~$ modem
Modem pipe: READY
uart:~$ AT
OK
uart:~$ AT+CGMR
M0F.503008
OK
uart:~$ AT#USBCFG?
#USBCFG: 1,1
OK
```

The explicit `modem AT+CGMR` syntax remains available. These are representative command examples, not a new transcript of the final build. Quoted raw parameters are retained by the shell argument handling. The wrapper is linked only when Modem Manager, Shell and Shell Aliases are enabled, and its C implementation is guarded by `CONFIG_SHELL_ALIASES`. This is a dependency on an internal Zephyr symbol, so revalidate on version upgrades.

## 5. USB Vendor Specific Serial driver

Imported class: `subsys/usb/host/class/usbh_vendor_serial.c`. It presents the USB bulk endpoints through the asynchronous UART API rather than CDC-ACM.

### 5.1. Local changes

| Change | Reason |
|---|---|
| VID/PID filters for `1BC7:1031` and `1BC7:1033`, FF/FF/FF | Match tested Telit AT interfaces |
| Restrict these Telit devices to interface 1 | Avoid selecting DIAG or the secondary port |
| Preserve original generic vendor class filter | Retain original matching behavior for other supported devices |
| Replace obsolete `usbh_xfer_free()` calls with `uhc_xfer_unref()` | Compatibility with the target host API |
| Readiness and cancellation | Wait for the serial binding, invalidate old USB references and handle late callbacks |
| RX zero length | Re-arm an active receive while preserving UART buffer ownership |
| TX and RX | USB transfers own copies. Match callbacks against the active transfer before accessing UART state. |

### 5.2. Shared async UART backend

Patch 10 edits `subsys/modem/backends/modem_backend_uart_async.c`. An OPENING bit guards event ordering. A close is queued once after TX, RX and both buffer-use bits are idle. A rejected buffer handoff releases the reservation. These changes affect other users of the same backend, so regression checks must include ordinary UART operation.

The application-side `modem_manager.c` and `at_client.c` belong in the application repository. In particular, `usbh_vs_wait_ready()` must be provided by the matching Vendor Serial implementation.

## 6. CDC-ECM host class integration

### 6.1. Import sequence

From [PR #100289](https://github.com/zephyrproject-rtos/zephyr/pull/100289), three commits were cherry-picked into `feature/usb-host`:

| Source commit | Local commit | Role |
|---|---|---|
| `52aea71cff6` | `978a90ef13a` | USB string descriptor request helpers |
| `54b5d04427d` | `11a85577446` | CDC notification structures |
| `764cd564af0` | `7575a57773b` | CDC-ECM host class implementation and integration |

The main driver is `subsys/usb/host/class/usbh_cdc_ecm.c`. The imports include prerequisites and build/configuration support; they are not just a copied C file. Exact imported file inventory can be obtained with `git diff --name-status fc5c4f7767c 7575a57773b` in the Zephyr repository.

### 6.2. Telit compatibility changes in the driver

| Area / function | Original behavior | Current local behavior |
|---|---|---|
| `cdc_ecm_filters[]` | Standard CDC ECM code triple | Preserve standard match; add VID/PID-specific `1BC7:1033`, 02/00/00 IAD match |
| `eth_api` | `DEVICE_API(ethernet, eth_api)` | `static const struct ethernet_api eth_api` for target API compatibility |
| `set_multicast_filters()` | Multicast request failure can abort setup | On `-EPIPE`, select all-multicast and clear selective multicast; retain warning |
| `usbh_cdc_ecm_probe()` | Reject descriptor maximum above normal frame limit | Accept maximum up to 16384-byte RX capacity |
| `copy_rx_frame()` | Attach USB buffer to network packet (zero-copy) | Validate frame bounds, allocate native network packet, copy and forward |
| `bulk_in_req_cb()` | Detach forwarded buffer, allocate replacement | Reset and reuse the transfer's own RX buffer |
| `USBH_CDC_ECM_DEVICE_DEFINE` | RX pool count = pipeline depth + network RX packet count | RX pool count = pipeline depth, size = 16384 bytes |
| `parse_notifications()` | Existing carrier handling | Preserve handling; retain UP/DOWN state logs |

The multicast fallback applies to an ECM request that stalls, not solely a Telit VID/PID. It can therefore affect other devices; general-device compatibility has not been verified. The IAD workaround is scoped to the tested Telit VID/PID.

### 6.3. RX buffer ownership and zero-copy trade-off

![ECM receive ownership](assets/cellular_modem_integration/ecm_rx.svg)

The modem advertises `wMaxSegmentSize = 16384`, while Zephyr exposes MTU 1500. The original ECM driver rejected the advertised maximum and provisioned a zero-copy buffer pool sized for Ethernet frames. Its successful RX path used `net_pkt_append_buffer(pkt, buf)` and transferred the USB buffer to the network stack. It then detached that buffer from the USB transfer and allocated a replacement.

At RX pipeline depth 1 and `CONFIG_NET_PKT_RX_COUNT=16`, the original count is 17. Enlarging every buffer to 16 KiB would consume 272 KiB of payload storage alone. Use the linker map for actual region limits and overhead.

| RX pool design | Data bytes (excluding overhead and other pools) |
|---|---:|
| Original, 17 × 1514 | 25,738 B (25.13 KiB) |
| Original count with 16 KiB per buffer | 278,528 B (272 KiB) |
| Current, 1 × 16 KiB | 16,384 B (16 KiB) |

The transfer retains its large USB buffer. Under the I/O lock, the bulk IN callback verifies slot identity, records the generation and copies a valid frame into a native packet with nonblocking allocation. It resets and resubmits the USB buffer, releases the lock, then checks generation before calling `net_recv_data()`. A rejected packet is unreferenced. If resubmission loses the disconnect race, patch 14 also frees the independent packet copy.

Stopping forwarding increments the generation and detaches slots before asynchronous dequeue. The completion owns final release of the class reference. A failed initial enqueue has no completion and the submitter must release its own allocation. RX accepts only frames from Ethernet header length through the lesser of the descriptor maximum and `NET_ETH_MAX_FRAME_SIZE`.

This avoids a 17-buffer large USB pool but introduces copying and a dependency on availability of native network buffers. It does **not** implement jumbo frames or aggregated Ethernet frame parsing. Whether a smaller USB transfer buffer is sufficient for this modem has not been proven. Throughput, queue pressure, long-running ownership and hotplug behavior require regression testing. Do not describe this as the only possible solution or a proven performance improvement.

### 6.4. TX and link handling

A TX slot remains occupied through a required terminating zero-length packet. A generation check rejects a send that crossed a session change during copying. The Ethernet API provides interface initialization, start/stop, capabilities, configuration and send. The TX path copies a network packet to a USB buffer and submits it on bulk OUT endpoint `0x04`; the existing ZLP path terminates transfers whose nonzero length is a multiple of endpoint MPS when required. The STM32 HAL correction in Chapter 12 ensures the PID follows the OUT toggle between packets. ECM network connection notifications control carrier state. Link UP alone does not configure IPv4 or select a route.

## 7. Native networking and operation

![Network interfaces](assets/cellular_modem_integration/network_path.svg)

On the observed target boot, the onboard Ethernet is `eth0` (interface 1); ECM is `eth1` (interface 2), device `usbh_cdc_ecm_eth0`. Interface numbers are runtime observations, not portable constants. The existing Network Manager starts DHCP for its current interface; it does not yet automatically configure/select the new cellular interface.

Representative manual procedure for the observed interface layout:

```text
net iface
net iface default 2
net dhcpv4 client start 2
net iface
net dns
```

Use the interface number reported by `net iface`. Start DHCP only when appropriate; changing the default interface changes route selection. Verify link, address, gateway, DNS and application destinations separately. An earlier diagnostic boot showed ECM carrier UP, DHCP initially disabled on interface 2, and the default interface still 1. Manual DHCP then succeeds on the first attempt:

| ECM parameter | Observed value |
|---|---|
| IPv4 | 192.168.225.20/24 |
| Gateway / DHCP server | 192.168.225.1 |
| Lease / renewal | 43200 s / 21600 s |
| MTU | 1500 |
| Advertised maximum segment | 16384 bytes |
| Carrier | ON |

Select the observed ECM interface before DHCP in this manual setup. The app currently filters events against the selected default. Persisted MQTT and TCP settings may override defaults. During the successful MQTT captures the broker was `broker.emqx.io:1883`. The private TCP target timed out even while MQTT worked.

## 8. What remains open

The SIM-free run showed pipe reopening and initial AT commands occasionally without an immediate OK. No ECM carrier came up in that capture. A separate powered SIM test showed DNS timeouts after a modem power cycle. [Chapter 15](15_usb_validation.md) separates these observations and documents the missing evidence. [Chapter 16](16_manager_roadmap.md) assigns DHCP and default-interface control to the future Network Manager.
