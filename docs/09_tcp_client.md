# 09 — TCP Client Service

> **19 December 2026 update** — [Current service isolation, recovery and target tests](20_service_isolation.md). This update supersedes older retry, startup and service coordination examples.

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-06  
**Status:** Persistent TCP client implemented with a Zbus Message Subscriber. Earlier firmware logs demonstrate connection timeout, reconnect and concurrent MQTT operation. The latest subscriber-based revision still requires target build and acceptance testing.

## 1. Purpose and architecture

The TCP Client Service transports outbound telemetry to a remote TCP server. Telemetry Manager owns report generation and scheduling; TCP Client owns its socket, connection lifecycle, framing and data transfer. MQTT and TCP independently consume the same published messages.

![TCP transport architecture](assets/tcp_client/architecture.svg)

The service uses one application thread, Zephyr BSD sockets, non-blocking IPv4 TCP and bounded socket polling. It uses a Zbus Message Subscriber, not a separate application `k_msgq`, listener callback or session-generation counter. No application ACK, heartbeat or additional worker thread is introduced.

## 2. Source organization and build configuration

```text
include/tcp_client.h
src/services/tcp/tcp_client.c
include/app_zbus.h
src/ipc/app_zbus.c
include/config_types.h
config/default_config.json
src/main.c
Kconfig
prj.conf
CMakeLists.txt
```

The archive already integrates the service in `main.c` and CMake under `CONFIG_APP_TCP_CLIENT`. The runtime `enabled` field controls operation independently of this compile-time option.

Relevant settings in the full project archive:

```ini
CONFIG_NET_TCP=y
CONFIG_APP_TCP_CLIENT=y
CONFIG_APP_CONFIG_RUNTIME=y
CONFIG_ZBUS=y
CONFIG_ZBUS_MSG_SUBSCRIBER=y
CONFIG_ZBUS_MSG_SUBSCRIBER_BUF_ALLOC_STATIC=y
CONFIG_ZBUS_MSG_SUBSCRIBER_NET_BUF_POOL_SIZE=16
CONFIG_ZBUS_MSG_SUBSCRIBER_NET_BUF_STATIC_DATA_SIZE=272
```

TCP settings explicitly present in the 6 December archived `prj.conf`:

```ini
CONFIG_NET_TCP_INIT_RETRANSMISSION_TIMEOUT=100
CONFIG_NET_TCP_RETRY_COUNT=9
```

These settings apply to the native TCP stack, including MQTT and HTTP connections. Verify the generated build `.config` before relying on them. The shared Zbus pool is not a per-subscriber allocation.

## 3. Runtime configuration

Example local test configuration (adapt host and port to the active server):

```json
{
    "tcp_client": {
        "enabled": true,
        "host": "10.134.104.208",
        "port": 50001,
        "connect_timeout_ms": 5000,
        "reconnect_interval_ms": 10000
    }
}
```

| Parameter | Purpose |
|---|---|
| `enabled` | Start or stop TCP service operation |
| `host` | Numeric IPv4 address; DNS resolution is not implemented |
| `port` | Remote TCP port, 1–65535 |
| `connect_timeout_ms` | Deadline for TCP connection establishment |
| `reconnect_interval_ms` | Delay after ordinary failure or disconnection |

The archive defaults to `enabled: false`, `192.168.1.100:5000`. The example above is not a change to the default JSON file. A fresh configuration snapshot is read before each session. A TCP configuration event during an active connection or a connection attempt cancels the old session. During reconnect wait the event may wake the thread early.

| Source constant | Value | Purpose |
|---|---:|---|
| `TCP_THREAD_STACK_SIZE` | 3072 bytes | Application thread stack; measure headroom |
| `TCP_THREAD_PRIORITY` | 7 | Application thread priority |
| `TCP_POLL_TIMEOUT_MS` | 500 ms | Maximum individual poll/network wait slice |
| `TCP_SEND_TIMEOUT_MS` | 5000 ms | Per-frame local submission deadline |
| `TCP_RX_BUFFER_SIZE` | 256 bytes | Bounded receive chunk |
| `TCP_MIN_SLEEP_MS` | 10 ms | Pace fast cycles and repeated attempts |
| `OUTBOUND_DATA_MAX_SIZE` | 256 bytes | Maximum JSON payload; TX buffer adds one newline byte |

## 4. Startup and connection lifecycle

`main()` calls `tcp_client_init()` once. `K_THREAD_DEFINE` creates a statically defined thread with delayed start (`SYS_FOREVER_MS`); `k_thread_start()` starts it. The service does not block `main()` while trying to connect.

![TCP connection lifecycle](assets/tcp_client/lifecycle.svg)

The outer `while (true)` reads configuration, checks enable status and waits for Network Manager readiness. The inner `while (ret == 0)` runs the active connection. The following is a simplified view, not a replacement for the source:

```c
ret = client_connect(&session, &config);
/* On success: claim channel, flush and enable subscriber. */
if (ret == 0) {
    atomic_set(&current_state, TCP_CLIENT_STATE_CONNECTED);
    while (ret == 0) {
        ret = client_process(&session);
        /* Pace fast cycles. */
    }
    atomic_set(&current_state, TCP_CLIENT_STATE_DISCONNECTED);
}
client_disconnect(&session);
/* Config or network changes restart the outer loop; otherwise wait. */
```

### 4.1 Function organization

| Function | Caller | Responsibility |
|---|---|---|
| `tcp_client_init()` | `main()` | Start the TCP thread |
| `tcp_client_thread()` | Zephyr kernel | Read config, wait network, connect, activate subscriber, run session, clean up and retry |
| `client_connect()` | TCP thread | Validate IPv4 endpoint, create non-blocking socket, wait for connect completion and check `SO_ERROR` |
| `client_process()` | TCP thread | Read one Zbus message if no frame is pending; poll, receive, send and detect failures |
| `client_check()` | Thread, connect, process | Consume TCP config event; check network readiness |
| `client_disconnect()` | TCP thread | Disable subscriber, drain FIFO, discard partial frame and close socket |
| `client_flush()` | Thread, disconnect | Drain the disabled subscriber with non-blocking reads |
| `client_wait()` | TCP thread | Wait for configuration event or timeout; sleep if runtime config is absent |
| `tcp_client_get_state()` | Other application modules | Read the atomic service state |

### 4.2 State and error handling

| State | Meaning |
|---|---|
| `IDLE` | Service disabled; waits for a TCP config change (or indefinitely without runtime config) |
| `WAITING_NETWORK` | Network Manager not ready or being checked |
| `CONNECTING` | Establishing the socket and activating subscriber |
| `CONNECTED` | Active local session; not proof of end-to-end delivery |
| `DISCONNECTED` | Active loop exited; cleanup/retry follows |
| `ERROR` | Configuration read, connect or activation failed |

Config read failures retry after one second. Normal failure waits the configured reconnect delay (fallback 1000 ms for an invalid nonpositive interval). `-ECANCELED` skips that delay and re-reads configuration; `-ENETDOWN` returns to network readiness checks. Failed connects and active sessions use the same cleanup function.

## 5. Non-blocking connection and session processing

`client_connect()` validates port, positive timeout and numeric IPv4 address, creates the socket with `zsock_socket()`, then uses `zsock_fcntl()` to set non-blocking mode. `zsock_connect()` may return `EINPROGRESS` or `EALREADY`. The thread polls for write readiness/error in slices bounded by the remaining connection deadline and checks `SO_ERROR`. A writable socket alone is not proof of successful connection.

![TCP active session processing](assets/tcp_client/session_flow.svg)

`client_process()` checks cancellation, loads a frame if none is pending and polls the socket. `POLLIN` is always requested; `POLLOUT` is requested only while a frame needs sending. This avoids repeatedly waking on an idle writable socket. Socket error flags, EOF (`recv() == 0`), fatal send/receive errors or the local send deadline end the session. `SO_ERROR` is read on socket error events when available; otherwise the code returns `-ENOTCONN`.

Incoming bytes are read in chunks of at most 256 bytes; application command parsing is not implemented. Temporary `EAGAIN`, `EWOULDBLOCK` and `EINTR` are tolerated, as is `ENOBUFS` on send. Fast successful cycles yield through a 10 ms sleep; normal idle poll already blocks. The sleep limits peak throughput deliberately for the current low-rate telemetry workload; CPU and throughput have not been measured on the final revision.

### 5.1 Blocking behavior

| Operation | Wait behavior |
|---|---|
| `client_wait(K_FOREVER)` | TCP config event via Config Manager; indefinite sleep without runtime support |
| `network_manager_wait_ready()` | Project Network Manager event wait, at most 500 ms per call |
| `zbus_sub_wait_msg(..., K_NO_WAIT)` | Non-blocking message dequeue; empty returns `-ENOMSG` |
| `zsock_poll()` | Socket readiness/error or timeout, at most 500 ms per call |
| `zsock_connect()` | Non-blocking request; completion checked by poll and `SO_ERROR` |
| `zsock_send()` / `zsock_recv()` | Non-blocking socket operations, not per-message ACK waits |
| `zbus_chan_claim()` | Up to 500 ms in subscriber activation/cleanup only |
| `k_sleep()` | 10 ms pacing in selected fast cycles |
| `client_wait(reconnect)` | Config event or configured delay (normally 10 s) |

These waits suspend the TCP thread rather than busy-waiting. They do not establish a hard real-time upper bound for every backend call or for `zsock_close()`. No socket operation is intentionally performed while holding the Zbus channel claim.

## 6. Zbus Message Subscriber and buffer policy

```c
ZBUS_MSG_SUBSCRIBER_DEFINE_WITH_ENABLE(tcp_subscriber, false);
ZBUS_CHAN_ADD_OBS(outbound_data_chan, tcp_subscriber, 0);
```

![Independent subscriber FIFOs and shared pool](assets/tcp_client/zbus_fifo.svg)

`outbound_data_chan` itself stores the last published message; the Message Subscriber mechanism queues independent message snapshots for each enabled subscriber. MQTT consuming one message does not remove TCP's copy. GNSS and sensor reports remain separate queued messages when successfully dispatched, even if published close together.

The latest implementation starts with the TCP subscriber disabled. After connecting, it claims the channel, flushes pending messages, enables the subscriber and releases the claim. On disconnect, it disables the subscriber, flushes the FIFO, discards the pending local frame and attempts a bounded channel claim followed by a second flush to account for an in-progress publication. If the claim fails, cleanup is logged as deferred; the next successful activation flushes again. Channel claims can cause a simultaneous `K_NO_WAIT` publication to fail. No extra queue is created.

The service fetches a new message only when the current frame is complete, using `zbus_sub_wait_msg(..., K_NO_WAIT)`. The local `tx_data` array is one in-flight frame, not a backlog. An empty FIFO is normal. A new Zbus message does not directly wake `zsock_poll()`; under idle conditions it is typically picked up on the next cycle (up to roughly 500 ms plus scheduling/pacing and any queued work).

### 6.1 Shared pool limitation

The archived configuration defines a shared static pool of 16 buffers, each with a 272-byte data area. MQTT and TCP have separate FIFOs but compete for pool capacity, including temporary publication allocations. There is no per-subscriber hard quota or automatic overwrite-oldest behavior in this design.

- When both services are disabled and their FIFOs drained, their subscribers do not accumulate new messages. Telemetry can continue publishing; the channel retains its latest value.
- When an enabled consumer stalls, its FIFO may grow. TCP's local 5-second send deadline and disconnect/flush policy reduce the risk, but do not guarantee pool availability under arbitrary publish rates or other stalled consumers.
- A full pool can cause publication or dispatch failure and affect other consumers; verify assertion/failure behavior against the actual Zephyr build. `K_NO_WAIT` prevents intentional waiting for buffers but does not make exhaustion harmless.
- No offline storage or reliable replay is provided. The design intentionally drops pending telemetry on disconnect.

System-wide overload isolation, MQTT send-stall handling and a safe loss/overwrite policy are follow-up work, not implemented safeguards in this TCP revision.

## 7. TCP framing, partial send and ACK handling

![TCP framing and native acknowledgement](assets/tcp_client/framing_ack.svg)

TCP is a byte stream. The sender copies `msg.len` JSON bytes and appends one literal LF (`\n`); no terminating NUL is transmitted. A server must accumulate bytes and split complete newline-delimited records, because a `recv()` may return a fragment, one frame or several frames. The telemetry JSON encoder is responsible for escaping embedded string newlines.

`tx_len`, `tx_offset` and `tx_deadline` belong to the TCP thread. If a send accepts only part of a frame, the next send starts at `tx_offset`. A complete local submission clears `tx_len`. A failure discards the unfinished frame; it is not resumed on a new socket. The log `TCP queued: N bytes` means bytes were accepted locally, not acknowledged by the remote application.

| Timeout / mechanism | Meaning |
|---|---|
| Connect deadline | Time allowed to establish the connection |
| Local send deadline | Time allowed to submit a complete frame to the local TCP stack |
| Native TCP ACK / retransmission | TCP stack tracks acknowledged byte sequences and retransmits unacknowledged data |
| Reconnect interval | Delay after an ordinary detected session failure |

The application does not wait for an ACK per frame. The configured retry count is nine; actual detection time depends on the TCP stack, timer/backoff behavior and network conditions. Local send deadline failure can end the session before native retransmission exhaustion. Socket errors are detected through poll and send/recv results, when the backend reports them. With neither TCP keepalive nor an application heartbeat, an idle silently broken connection may remain undetected. A TCP ACK is not proof that the server application processed or stored the JSON.

## 8. Target test and troubleshooting

![Local TCP test topology](assets/tcp_client/test_topology.svg)

For the local Android test endpoint, use a server listening on the same IPv4 address and port configured in the STM32. For example, from a Windows terminal with ADB connected:

```cmd
adb shell nc -4 -s 10.134.104.208 -l -p 50001
```

This command uses the Android netcat implementation available during development; syntax may differ on other versions. Check the actual Android IP and listener port. If netcat exits when the connection closes, restart it before testing reconnect. Do not assume gateway IP always identifies the intended server. A PC-based TCP listener can be used instead.

Expected logs (illustrative, not a captured trace from the final revision):

```text
TCP client started
Connecting to 10.134.104.208:50001
TCP connected
TCP queued: 139 bytes
TCP ended: <negative errno>; retry in 10000 ms
Connecting to 10.134.104.208:50001
```

Debug-level logging must be enabled to see `TCP queued`. If connection fails, check server listener, IP/port, subnet/firewall and Network Manager READY state. `-116` in the supplied Zephyr serial log corresponds to `-ETIMEDOUT`; use `SO_ERROR` and packet capture where available to investigate failures.

### 8.1 Acceptance checklist

| Test | Expected result | Evidence/status |
|---|---|---|
| Server unreachable | Connect attempt ends around 5 s; retry after 10 s | Observed in earlier device log, not final revision |
| TCP failure with active MQTT | MQTT telemetry continues | Observed in earlier device log |
| Boot disabled, enable via config | Thread wakes and connects | Final target test pending |
| Server available | Connected state and newline-delimited JSON | Final target test pending |
| GNSS/sensors/I/O/system burst | Distinct complete frames when dispatch succeeds | Final target test pending |
| MQTT and TCP connected | Independent copies of each report | Final target test pending |
| Server normal close / RST | Detect EOF/error, disable/flush, reconnect | Final target test pending |
| ACK blackhole / zero-window peer | Native failure or local send deadline; clean retry | Final target test pending |
| Partial writes / temporary buffer error | Preserve offset; retry within frame deadline | Final target test pending |
| Disable/change host or port while connected | Cancel and apply new config | Final target test pending |
| Ethernet unplug/replug | Cancel session and reconnect after READY | Final target test pending |
| Pool pressure / stalled MQTT or TCP | Observe publish errors and recovery; check assertion behavior | Open system-level risk |
| Repeated failed connect / 24-hour run | No leaked sockets, contexts or Zbus buffers; adequate stack headroom | Final target test pending |

## 9. Known limitations and next work

- The current source targets numeric IPv4 and plain TCP. DNS, TLS, inbound command parsing, idle keepalive and offline storage are outside this revision.
- Shared Zbus pool exhaustion is not fully solved. Evaluate it together with MQTT before claiming fault isolation.
- Zephyr v4.3.0 has a reported pending-handshake cleanup issue; review [issue #106776](https://github.com/zephyrproject-rtos/zephyr/issues/106776), [fix #106817](https://github.com/zephyrproject-rtos/zephyr/pull/106817) and the [4.3 backport #106936](https://github.com/zephyrproject-rtos/zephyr/pull/106936). Verify whether the local Zephyr tree contains the fix and stress-test failed connection cleanup.
- The current implementation is a development baseline, not a guarantee of lock-free or loss-free behavior under every network condition. Final target build, real ACK-loss testing and long-duration resource measurements remain necessary.

## References

- [System Architecture](00_system_architecture.md)
- [Network Manager](01_network_managment.md)
- [Configuration Manager](03_configuration_manager.md)
- [Telemetry Manager](06_telemetry_manager.md)
- [MQTT Service](07_mqtt_service.md)
- [Zephyr v4.3.0 BSD sockets](https://docs.zephyrproject.org/4.3.0/connectivity/networking/api/sockets.html)
- [Zephyr v4.3.0 Zbus source](https://github.com/zephyrproject-rtos/zephyr/tree/v4.3.0/subsys/zbus)

**Source baseline:** Latest documented `tcp_client.c` (2026-12-06), the `iot-edge(3).zip` project headers/configuration and existing MQTT documentation, and the earlier serial log `Pasted text(20261206-132913).txt`. This documentation-only update does not modify firmware or run new target/host tests. Other numbered chapters and the documentation index are intentionally outside the delivery scope.
