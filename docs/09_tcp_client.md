# 09 — TCP Client Service

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-05  
**Status:** One-shot IPv4 connection prototype implemented. Persistent session and Zbus integration are the agreed next development task, not implemented yet.

## 1. Current baseline

The last full archive contains `include/tcp_client.h` and `src/services/tcp/tcp_client.c`. `tcp_client_init()` starts a statically defined thread (2048-byte stack, priority 7 in the archive). It reads configuration once, exits if disabled, waits for network readiness, creates an IPv4 TCP socket, parses the numeric address using `zsock_inet_pton()`, connects with `zsock_connect()`, closes the socket, and exits. It reports an atomic state through `tcp_client_get_state()`. It has no ongoing Zbus subscriber, send/receive loop, DNS lookup, reconnect or explicit configured connection timeout. Merely setting `enabled` later cannot restart this ended thread.

## 2. Configuration

```json
{"enabled":false,"host":"192.168.1.100","port":5000,"connect_timeout_ms":5000,"reconnect_interval_ms":10000}
```

| Field | Meaning / proposed use |
|---|---|
| enabled | Keep service active while enabled |
| host | Numeric IPv4 initially; DNS hostname support can follow |
| port | Remote TCP port, 1–65535 |
| connect_timeout_ms | Maximum wait for one connection attempt, 100–60000 ms |
| reconnect_interval_ms | Delay after failure or disconnect, 100–3600000 ms |

The last two fields are already validated by Config Manager, but the prototype does not use them. With a 5-second timeout and 10-second reconnect delay, a silent endpoint would be retried around 15 seconds after starting the preceding attempt. Immediate refusal can finish sooner; the next attempt would then follow the 10-second delay. Define connection timeout as TCP establishment, not DNS or data-send time. No extra send interval is needed: telemetry already controls report timing.

## 3. Planned nested lifecycle

```mermaid
flowchart TD
  A[Outer loop: config snapshot] --> B{Enabled?}
  B -->|No| C[Wait config change]
  C --> A
  B -->|Yes| D[Wait network with bounded recheck]
  D --> E[Create socket / bounded connect]
  E --> F{Connected?}
  F -->|No| K[Close socket if open]
  F -->|Yes| G[Flush then enable message subscriber]
  G --> H[Inner loop: wait / check state / send]
  H -->|Healthy| H
  H -->|Failure / relevant config change| I[Disable subscriber and drain]
  I --> K
  K --> J[Reconnect delay or config event]
  J --> A
```

The service owns its socket and connection state. Do not add a separate TX thread initially. Follow the MQTT lifecycle style, but do not copy MQTT-specific keepalive or packet processing. Disabled and reconnect waits should be interruptible by configuration events; active-session changes must be noticed within a bounded time. Re-read a config snapshot before reconnecting; do not use stale host/port. Avoid waiting the old reconnect delay when the user explicitly changes or disables the endpoint.

For a bounded TCP connect, consider nonblocking connect followed by socket polling and a `SO_ERROR` check; a writable socket is not proof of successful connection. Verify supported Zephyr socket options and behavior with the actual target. Define whether to restore blocking mode; send must also have a finite wait policy. Handle network-not-ready and peer closure separately from empty Zbus queue.

## 4. Planned Zbus and framing

Register a separate Message Subscriber for `outbound_data_chan`. It starts disabled, is flushed and enabled only after connecting, then disabled and drained before closing a session. MQTT and TCP receive independent copies; pool capacity is shared. With no connection, do not collect stale telemetry. The chosen initial policy is best effort, without offline storage or retransmission at the application layer.

TCP is a byte stream. Proposed framing: send exactly `msg.len` JSON bytes followed by one newline (`\n`); no NUL byte. A receiver must accumulate fragments and split on newline, not assume a recv equals one message. JSON-escaped newlines inside a string are not literal frame delimiters. If send returns a positive partial count, continue from that offset; handle errors, zero progress and timeout. On failure, discard the unfinished frame and close the connection. Do not continue a partial frame on a new connection. A successful local send does not prove the server processed the report.

The active loop must detect socket hangup/peer close even when no telemetry is due. Use a bounded wait and inspect socket state; do not wait forever solely on Zbus. Incoming command processing is deferred, but peer closure/readability still needs a defined policy. TCP keepalive, TLS and inbound command dispatch are future features.

## 5. Acceptance tests for the next session

| Case | Expected behavior |
|---|---|
| Boot disabled, enable via config | Persistent thread starts connection attempts |
| Server unreachable / refuses | Bounded connect attempt; configured retry delay |
| Server available | Connection stays open; subscriber enabled |
| Four simultaneous telemetry reports | Four complete newline-delimited JSON frames |
| MQTT and TCP both connected | Independent deliveries; no consumer steals another's message |
| Partial send / stalled peer | Bounded send or disconnect; no infinite block |
| Server disconnects during idle | Detect closure, drain and reconnect |
| Disable or change host/port online | Exit old session, apply new snapshot |
| Ethernet unplug/replug | No busy-loop; reconnect after readiness |
| Queue pool exhausted | Log/drop according to best-effort policy; measure impact on MQTT |

Use a local test server reachable from the board, capture received bytes and compare against serial logs. Check actual retry and timeout elapsed times rather than relying on log text. Test stack headroom and resource cleanup after repeated failures. No tests in this table have been executed for the proposed implementation.

## References

- [Configuration Manager](03_configuration_manager.md)
- [Telemetry Manager](06_telemetry_manager.md)
- [MQTT Service](07_mqtt_service.md)
- [Zephyr 4.3 sockets](https://docs.zephyrproject.org/4.3.0/connectivity/networking/api/sockets.html)
