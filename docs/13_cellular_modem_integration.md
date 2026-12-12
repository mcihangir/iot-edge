# 13 — Cellular Modem Integration

**Project:** IoT-Edge · Zephyr v4.5.0 · STM32 NUCLEO-H563ZI · Telit LE910C4-WWX  
**Date:** 2026-12-11  
**Status:** Initial integration source prepared in `iot-edge-modem-integration.zip`; build/flash and AT tests pending. Direct AT routing is a proposed change, not implemented in the current package.

## 1. Design

Cellular connectivity is a technology-specific component below Network Manager and independent of TCP, MQTT and HTTP services. Wi-Fi and Bluetooth may receive their own folders later. Do not create a separate AT test application or replace the existing console. See [12](12_usb_host.md) for the USB driver changes.

![Cellular architecture](assets/cellular_modem_integration/architecture.svg)

| Component | Responsibility |
|---|---|
| `modem_manager.c` | Initialize USB host and UART backend, own the worker and modem lifecycle |
| `at_client.c` | Attach to Modem Pipe, submit complete AT commands and process incoming data |
| `shell_modem.c` | Existing Shell integration and response formatting |
| Zephyr Modem Pipe | Transport-independent asynchronous byte-stream interface |
| Zephyr Modem UART Backend | Bridge Pipe to the virtual asynchronous UART |
| Network Manager | IP-interface selection, DHCP and network state; Ethernet remains the current data plane |

The AT Client must not assume USB-specific details. Modem Manager owns the underlying transport and will arbitrate manual and automatic commands later. Modem Chat is a native Zephyr consumer of Modem Pipe, not a replacement for the Pipe itself.

## 2. Source layout and build

```text
include/
├── modem_manager.h
└── at_client.h
src/
├── connectivity/
│   └── cellular/
│       ├── modem_manager.c
│       └── at_client.c
├── shell/
│   ├── shell_config.c
│   └── shell_modem.c
└── main.c
```

Public headers remain in the existing `include/` directory. The prior empty `src/connectivity/cellular.c` is superseded by this grouped layout. Future Wi-Fi and Bluetooth directories are not required yet.

`CONFIG_APP_MODEM_MANAGER` enables both cellular source files. The Shell adapter is built when `CONFIG_SHELL` is enabled. `main()` invokes `modem_manager_init()` conditionally; a reported failure does not stop existing services. This API starts a worker and does not guarantee eventual USB initialization success.

```ini
CONFIG_APP_MODEM_MANAGER=y
CONFIG_USB_HOST_STACK=y
CONFIG_USBH_VENDOR_SERIAL=y
CONFIG_MODEM_MODULES=y
CONFIG_MODEM_PIPE=y
CONFIG_MODEM_BACKEND_UART=y
CONFIG_MODEM_BACKEND_UART_ASYNC=y
CONFIG_UART_ASYNC_API=y
```

Keep `CONFIG_SHELL=y` and `CONFIG_SHELL_BACKEND_SERIAL=y`. The previous standalone bridge used `CONFIG_UART_PIPE` and `zephyr,uart-pipe`; neither is required by the integrated code. The PG6 VBUS overlay is already in the application.

## 3. Startup and execution contexts

![Modem startup](assets/cellular_modem_integration/startup.svg)

The prepared worker uses a 3072-byte stack and preemptive priority 7. These are initial values, not measured requirements. It checks `usbh_vs_0`, initializes/enables USB Host, sleeps for 3000 ms to reproduce POC timing, constructs a UART backend with 128-byte RX and TX buffers, attaches the AT Client and opens the pipe with a 100 ms timeout. Only this worker waits; the application main thread does not wait for enumeration. `device_is_ready()` confirms the virtual UART device is initialized, not that a physical modem is attached. A fixed delay is not a robust enumeration mechanism.

If initialization fails, the current worker logs the error and exits. Its `started` flag prevents a second start; recovery is not implemented. `at_client_is_ready()` reports Pipe OPENED/CLOSED events, not SIM or cellular registration, nor definitive physical USB availability.

### 3.1. API contract

| API | Current behavior |
|---|---|
| `modem_manager_init()` | Launch worker once; return without waiting for hardware |
| `modem_manager_is_ready()` | Delegate to AT Client pipe-open flag |
| `modem_manager_send_at()` | Delegate command submission with receive callback |
| `at_client_attach()` | Register sole pipe event callback before opening |
| `at_client_send()` | Validate and submit command bytes plus CR; return immediately after submission |
| `at_client_rx_loop()` | Wait on receive semaphore and drain available data in worker context |

## 4. Manual command and receive path

![AT command sequence](assets/cellular_modem_integration/at_sequence.svg)

The current Shell command is registered with `SHELL_CMD_ARG_REGISTER(modem, ..., 1, SHELL_OPT_ARG_RAW)`. Its raw argument preserves the original AT parameter quoting. `modem` alone reports pipe readiness; `modem AT+CGMR` sends the AT string.

The AT Client rejects an empty command or embedded CR/LF and accepts up to 127 bytes before appending CR into a 128-byte TX array. It uses a non-waiting mutex during submission and stores the receive callback under a spinlock before transmitting. A positive short write returns `-EIO`, zero returns `-EAGAIN`, and negative errors propagate. It does not guarantee that a short write had no effect on the modem. Do not blindly retry a command that may have been partially sent. Successful submission does not mean a final `OK` has arrived.

The Pipe callback sets an atomic open flag or signals a binary receive semaphore. The worker waits without polling, drains `modem_pipe_receive()` in 128-byte chunks and invokes the registered receiver outside the spinlock. `shell_modem.c` accumulates lines into a 256-byte buffer, displays non-empty lines via `shell_print()` and flushes long lines in chunks. Output is formatted text, not a byte-perfect transparent UART bridge. Incoming data without a registered receiver is not displayed. The receiver persists after the first command; URCs may be printed through that receiver.

The current mutex serializes submissions only, not complete AT transactions. Send one command at a time and wait for final response manually. No response timeout, response parser, automatic retry, or transaction arbitration exists yet. No application `k_msgq` is introduced. TX/RX memory use and worker stack headroom require target measurement.

## 5. Proposed direct AT routing

![Proposed terminal routing](assets/cellular_modem_integration/shell_routing.svg)

Desired usage (not implemented yet):

```text
uart:~$ AT
OK
uart:~$ AT+CGMR
M0F.503008
OK
uart:~$ AT#USBCFG?
#USBCFG: 1,1
OK
uart:~$ config get mqtt_client keepalive_sec
120
```

The example modem values were observed in the earlier POC; the direct Shell syntax itself has not been tested. The desired router distinguishes a complete AT command line from native Shell commands. For a recognized AT line, preserve its bytes (including quotes and spaces) and forward it through `modem_manager_send_at()`. Append one CR only. Other commands must retain standard Shell editing, parsing, history, help, completion and dispatch. Keep `modem` for lifecycle/status operations if needed.

The Zephyr Shell resolves registered command names; registering `AT` alone cannot catch arbitrary `AT+...` and `AT#...` commands. The documented `shell_set_bypass()` delivers raw input instead of normal Shell handling, so persistent bypass would disable normal commands unless they are reimplemented. A separate AT session with bypass and an explicit exit is a supported alternative, but not the requested seamless single prompt. Verify the v4.5.0 Shell implementation for a pre-tokenization interception point; if a small local Shell patch is required, isolate and document it. Do not assume a public unknown-command or prefix hook exists. A possible compatibility option is to keep the current `modem AT...` raw command until the router is tested. No Shell core edits are part of the current integration package.

Reference: [Zephyr Shell API](https://docs.zephyrproject.org/latest/doxygen/html/group__shell__api.html) and [Shell documentation](https://docs.zephyrproject.org/latest/services/shell/index.html).

## 6. Test procedure and acceptance

1. Connect the powered modem EVB to the NUCLEO USB USER host connector; use ST-LINK VCOM for the existing Shell.
2. Pristine Build on `nucleo_h563zi` using SDK 1.0.1; inspect build configuration and RAM/flash usage. Flash and reset.
3. Confirm normal startup, USB enumeration, correct claimed VID/PID/interface and Pipe opening. A log saying “Manual AT client ready” is not sufficient on its own.
4. Test the **current** syntax: `modem`, `modem AT`, `modem AT+CGMR`, `modem AT#USBCFG?`, `modem AT+CSQ`; wait for each final response. Try an invalid AT command and verify `ERROR`.
5. Check existing Shell `config`/`net` commands, DHCP, web GET/PUT, NVS restoration, TCP/MQTT on reachable servers. Test quoted AT parameters with a known safe query or test command, not an unintended configuration change.
6. After implementing the proposed router, repeat AT tests without the prefix; verify ordinary Shell commands and quoted/raw input. Test line-length rejection, modem-not-ready and short submission errors.
7. Test disconnect/reconnect and late attachment only when recovery support is implemented; do not claim success from a reset-only recovery.

## 7. Roadmap

| Stage | Scope | State |
|---|---|---|
| USB Host and vendor class | Local driver integration | Transferred, target validation pending |
| Manual AT Client | Pipe and Shell path | Source prepared |
| Direct AT router | Transparent command-line routing with ordinary Shell retained | Proposed |
| Modem Chat | Script execution, response matching, URCs | Planned |
| Lifecycle | Attachment, SIM, registration, APN, timeout/retry and recovery | Planned |
| CDC-ECM | Separate USB network interface, link and IP setup | Planned |
| Network Manager | Ethernet/cellular policy and interface switching | Planned |
| Secondary port/GNSS | NMEA routing where supported | Planned |

Modem Chat and manual AT must not independently attach consumers to the same Pipe at the same time. Use explicit exclusive ownership or a single unified command dispatcher; alternatively, a separate validated AT interface may provide independent access. The one-write AT workaround must be checked against Chat's transmit behavior. CDC-ECM requires its own host class driver, module-side activation and network interface integration; changing `#USBCFG` alone does not create a usable IP interface. PPP remains a possible fallback, not the current design.

**Evidence boundary:** This chapter describes the supplied initial integration ZIP, the previously observed AT POC and proposed next steps separately. No integrated USB hardware test or direct AT routing test has been reported at this revision.
