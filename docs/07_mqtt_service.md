# 07 — MQTT Client Service

[Full firmware downloads over HTTP and FTP](26_firmware_update.md)

The subscribed MQTT loop provides a session heartbeat to update supervision.
The response mailbox carries the final boot outcome after reconnect. A change of
broker, port, user, client ID or command topic prevents replay to that route.

**Project:** IoT-Edge · Zephyr v4.5.0 (includes earlier v4.3.0 examples) · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-14  
**Status:** DNS, MQTT connection, subscription acknowledgement and outbound telemetry demonstrated on target. Inbound application commands and active-session configuration updates are not yet verified.

## 1. Purpose and architecture

The MQTT Client Service is a transport adapter between the internal application message bus and an external MQTT broker. It manages its own connection lifecycle, receives outbound JSON messages from Zbus and sends them through Zephyr's native MQTT library. It does not determine telemetry report types or reporting intervals.

![MQTT service architecture](assets/mqtt_service/architecture.svg)

The current implementation uses MQTT 3.1.1 over plain TCP/IPv4, with one application thread for both transmit and receive operations. The PC browser uses secure WebSocket (WSS) to reach the same broker; the device itself does not use WebSocket. The broker forwards publications to subscribers on the matching topic.

## 2. Source organization and build configuration

```text
include/mqtt_client.h
src/services/mqtt/mqtt_client.c
include/app_zbus.h
src/ipc/app_zbus.c
include/config_types.h
src/config_manager/config_manager.c
src/main.c
Kconfig
prj.conf
CMakeLists.txt
```

`CONFIG_APP_MQTT_CLIENT` controls whether the service is compiled. `CONFIG_MQTT_LIB` provides the Zephyr MQTT library; `CONFIG_DNS_RESOLVER` is required for domain-name resolution. The JSON `enabled` switch controls runtime operation independently of the compile-time option.

Relevant settings in the last full archive:

```ini
CONFIG_APP_MQTT_CLIENT=y
CONFIG_ZBUS=y
CONFIG_ZBUS_MSG_SUBSCRIBER=y
CONFIG_ZBUS_MSG_SUBSCRIBER_BUF_ALLOC_STATIC=y
CONFIG_ZBUS_MSG_SUBSCRIBER_NET_BUF_POOL_SIZE=16
CONFIG_ZBUS_MSG_SUBSCRIBER_NET_BUF_STATIC_DATA_SIZE=272
CONFIG_ZVFS_EVENTFD_MAX=4
```

The Zbus pool settings are present in the archived prj.conf; inspect the generated `.config` for the actual flashed build. The static data area includes space beyond the 258-byte outbound message for internal metadata. The shared pool also needs room for temporary publication buffers and other Message Subscribers. Four eventfd objects provide capacity for the HTTP server and network socket service with spare headroom; see Section 10.

## 3. Runtime configuration

Test configuration:

```json
{
    "mqtt_client": {
        "enabled": true,
        "host": "broker.hivemq.com",
        "port": 1883,
        "client_id": "iot-edge-h563zi-test-8f31",
        "username": "",
        "password": "",
        "publish_topic": "iot-edge/h563zi-test-8f31/telemetry",
        "subscribe_topic": "iot-edge/h563zi-test-8f31/command",
        "keepalive_sec": 60,
        "reconnect_interval_ms": 10000
    }
}
```

| Parameter | Purpose |
|---|---|
| `enabled` | Enable or disable MQTT service |
| `host` | DNS hostname or IPv4 address |
| `port` | Broker TCP port, 1–65535 |
| `client_id` | Unique identifier for the broker session |
| `username` | Optional MQTT user, up to 63 bytes |
| `password` | Optional password, up to 63 bytes, requires a username |
| `publish_topic` | Destination for outbound telemetry |
| `subscribe_topic` | Topic filter for incoming messages |
| `keepalive_sec` | MQTT keepalive period; 0 disables protocol keepalive |
| `reconnect_interval_ms` | Delay before retrying a failed session |

The development profile uses QoS 0, clean session, retain false, and anonymous access by default. The MQTT worker supplies non-empty credentials at CONNECT and clears both pointers on anonymous reconnect. There is no device-side TLS. See [credential handling](19_credentials.md). These are design choices, not MQTT requirements. Do not send confidential data through this public broker. Use a unique client ID to avoid disconnecting another client with the same ID.

The build default is `broker.hivemq.com:1883`. A saved MQTT configuration in NVS takes precedence. Check `config get mqtt_client host` on an upgraded board. Clear any password and username before switching to a public broker. A host-only edit preserves credentials. The thread reloads the configuration when its current attempt is canceled or the session ends.

## 4. Startup and connection lifecycle

`main()` calls `mqtt_service_init()` once, after application configuration initialization. The function starts the statically defined MQTT thread. It does not perform periodic reconnect operations itself.

```c
void mqtt_service_init(void)
{
    k_thread_start(mqtt_tid);
}
```

The service initializer is intentionally named differently from Zephyr's `mqtt_client_init(struct mqtt_client *)`, which initializes the library context.

See [current session behavior](20_service_isolation.md).

The outer `while (true)` loop owns the lifecycle. It reads configuration, waits for network readiness, resolves the broker, initializes the MQTT context, connects and sends a subscription request. The worker processes inbound packets while waiting up to 10 seconds for a matching successful QoS 0 SUBACK. Only then does it flush and enable the Zbus subscriber under the channel lock. Rejection closes the session and enters bounded backoff.

The inner `while (connected)` loop owns the active session. It processes socket input, services keepalive and sends queued outbound messages. Any detected fatal error breaks the inner loop, disables and drains the subscriber, aborts the connection, and proceeds to the reconnect wait.

| Condition | Current behavior |
|---|---|
| Configuration read error | Log; retry after 1 second |
| MQTT disabled | Wait for configuration change (or indefinitely without runtime config) |
| Network not ready | Wait up to 5 seconds, then re-read configuration |
| DNS or MQTT setup failure | Retry with bounded backoff from the configured initial delay |
| Active connection failure detected | Abort, discard pending messages, then reconnect |
| Configuration changes during reconnect wait | Can wake the thread earlier if runtime events are enabled |

The session guard checks the route generation, network readiness and MQTT configuration changes. A stale session stops using its socket. A change can wake the retry wait. A blocking call must return before the worker can react.

The worker tracks the open TCP transport separately from broker acceptance. For a stale route, it requests [zero linger](17_network_manager.md#stale-socket-cleanup) before MQTT abort. A library disconnect clears transport ownership.

## 5. Socket polling, callbacks and keepalive

![Active session and callback flow](assets/mqtt_service/session_flow.svg)

The active loop is conceptually:

```c
while (connected && session_valid()) {
    ret = client_process(MQTT_POLL_TIMEOUT_MS);
    if (ret < 0) {
        break;
    }
    if (!session_valid()) {
        break;
    }
    ret = mqtt_live(&client);
    if (ret < 0 && ret != -EAGAIN) {
        break;
    }
    ret = client_publish(&config);
    if (ret < 0) {
        break;
    }
}
```

The thread polls for up to 500 ms. An invalid descriptor or stale session stops input immediately. If the broker sends a CONNACK and closes the socket, both POLLIN and POLLHUP can be present. The worker processes readable data before treating HUP or ERR as terminal. Only the closing path allows additional reads, each with zero poll timeout and a limit of four input calls in total. An incomplete final packet can still be lost. The worker never proceeds to subscription, keepalive or publication after observing closure.

A rejected CONNACK records the broker code in the log and returns `-ECONNREFUSED`. A following DISCONNECT preserves the earlier failure. A closure without readable data cannot identify a broker rejection. The retry interval and route policy are unchanged.

```mermaid
flowchart TD
    A[Poll socket] --> B{Valid socket and session?}
    B -->|No| X[End attempt]
    B -->|Yes| C{Readable?}
    C -->|Yes| D[Process MQTT input]
    D --> E{Callback or input failure?}
    E -->|Yes| X
    E -->|No| F{HUP or ERR?}
    C -->|No| F
    F -->|Yes| G[Bound remaining reads and close]
    G --> X
    F -->|No| H[Continue session]
```

`client.evt_cb = mqtt_event_handler` registers a function pointer with the MQTT library. The callback is invoked by the library while it processes events in the application's MQTT calls; it is not a separate application thread. For example, `mqtt_input()` processes a CONNACK and invokes the callback. A successful CONNACK sets `connected = true`; disconnect events set it to false and record a session error. `client_prepare()` and disconnect cleanup also reset the flag. A loop can exit via `break` before the flag is reset.

| MQTT event | Role |
|---|---|
| `MQTT_EVT_CONNACK` | Broker connection acceptance or rejection |
| `MQTT_EVT_DISCONNECT` | Connection loss / termination notification |
| `MQTT_EVT_SUBACK` | Validate message ID 1 and exactly one successful QoS 0 result |
| `MQTT_EVT_PUBLISH` | Read fragments with a 5 s total deadline. Log byte count at debug level |
| `MQTT_EVT_PINGRESP` | Broker response to keepalive ping |

The [Command Manager](24_command_manager.md) receives complete JSON commands on the configured subscription through a nonblocking FIFO. Replies use a separate FIFO and the derived response topic. Telemetry stays on Zbus. Commands are active even on the default public broker. Broker and board validation are pending.

### 5.1 Blocking behavior

| Operation | Wait behavior |
|---|---|
| `network_manager_wait_ready()` | Event or 5 s timeout |
| `zsock_getaddrinfo()` | DNS resolution; resolver timeout and retry behavior |
| `mqtt_connect()` / CONNACK wait | TCP connect timeout and application CONNACK deadline |
| `zsock_poll()` | Socket event or 500 ms timeout during an active session |
| `zbus_sub_wait_msg(..., K_NO_WAIT)` | Non-blocking FIFO read |
| `mqtt_publish()` / payload read | Request a 5 s send timeout after CONNACK. Read payload fragments without blocking |
| `config_wait_changed()` | Configuration event or retry timeout; indefinite when disabled |

The 500 ms poll timeout bounds the idle socket wait, not the complete loop latency. Zbus messages do not wake the socket poll. They remain queued until the thread resumes and drains them.

### 5.2 MQTT keepalive

![Keepalive exchange](assets/mqtt_service/keepalive.svg)

The client announces `keepalive_sec` in the CONNECT packet. Under MQTT 3.1.1, a nonzero keepalive specifies the maximum interval between outgoing MQTT control packets. If no other packet is sent in time, the client must send PINGREQ; the broker responds with PINGRESP. The broker must disconnect a client that sends no control packet within 1.5 times the announced interval (90 seconds for the 60-second test setting). Other broker, network or NAT timeouts can also close the connection.

`mqtt_live()` checks the library's timing and sends PINGREQ when needed. A not-yet-due `-EAGAIN` is not treated as a session error. Regular PUBLISH traffic also refreshes the transmit timing. With GNSS reports every 10 seconds, additional pings are normally unnecessary. Each PINGREQ and PINGRESP is two MQTT bytes; actual data usage includes TCP/IP and acknowledgement overhead. For cellular devices, radio wake-ups and NAT timeout behavior may matter more than payload size.

Keepalive zero disables this MQTT protocol timer, not every network timeout. A future event-driven implementation can calculate a deadline using `mqtt_keepalive_time_left()` and handle the disabled case appropriately.

## 6. Zbus Message Subscriber

![Message subscriber queue](assets/mqtt_service/zbus_fifo.svg)

A regular Zbus channel contains the latest published message. A regular Subscriber receives channel notifications, so reading the channel later may return a newer value. A Message Subscriber instead queues copies of individual publications in its internal FIFO. It is therefore appropriate for consecutive GNSS, sensors, I/O and system packets.

```c
ZBUS_MSG_SUBSCRIBER_DEFINE_WITH_ENABLE(mqtt_subscriber, false);
ZBUS_CHAN_ADD_OBS(outbound_data_chan, mqtt_subscriber, 0);
```

The subscriber begins disabled. The MQTT thread enables it during a connected session and disables and drains it when the session ends. No separate application `k_msgq`, listener callback, TX thread or RX thread is required.

```c
struct outbound_data_msg msg;
const struct zbus_channel *chan;

ret = zbus_sub_wait_msg(&mqtt_subscriber, &chan, &msg, K_NO_WAIT);
```

A successful call removes one queued message and copies it into `msg`. An empty queue is not a network error; the implementation treats the empty-queue return as normal completion. `client_publish()` handles up to eight messages per invocation, a chosen fairness limit so the thread can return to socket processing and keepalive. This limit is independent of the Zbus pool size.

## 7. MQTT publication

The transport sets the configured topic, QoS 0, retain false, and the exact payload length, then calls Zephyr's `mqtt_publish()`. The structure below illustrates the publication contract, omitting surrounding queue and error handling:

```c
struct mqtt_publish_param param = {
    .message = {
        .topic = {
            .topic = {
                .utf8 = (const uint8_t *)config->publish_topic,
                .size = strlen(config->publish_topic),
            },
            .qos = MQTT_QOS_0_AT_MOST_ONCE,
        },
        .payload = {
            .data = (uint8_t *)msg.payload,
            .len = msg.len,
        },
    },
    .message_id = 0,
    .dup_flag = 0,
    .retain_flag = 0,
};
ret = mqtt_publish(&client, &param);
```

The service validates the message length before submission. QoS 0 means there is no MQTT PUBACK confirming broker receipt. A successful local return is not proof of end-to-end delivery; the web subscriber was used to verify actual receipt.

The current policy is best effort: reports are not queued while MQTT is disconnected, pending reports are discarded on disconnect, and a failed publication is not replayed. Buffer exhaustion or network errors can lose messages. This is not a persistent telemetry store.

## 8. Function inventory

| Function | Responsibility |
|---|---|
| `mqtt_service_init()` | Start the application thread |
| `mqtt_thread()` | Configuration, network readiness, connection lifecycle, session loop |
| `broker_resolve()` | Resolve IPv4 broker endpoint |
| `client_prepare()` | Initialize library context, callback and buffers |
| `client_connect()` | Connect and wait for successful CONNACK |
| `client_subscribe()` | Submit broker subscription |
| `client_process()` | Poll socket and process incoming packets |
| `mqtt_event_handler()` | Handle library events and connection state |
| `client_publish()` | Drain bounded Zbus messages and send them |
| `client_flush()` | Discard pending subscriber messages |

## 9. Target verification

![Test topology](assets/mqtt_service/test_topology.svg)

After resolving the eventfd allocation issue, UART logs showed the following successful boot sequence on 5 December 2026:

| Milestone | Uptime |
|---|---:|
| Ethernet interface UP | 2.151 s |
| DHCP bound / Network READY | 2.168 s |
| DNS resolved broker | 2.583 s |
| MQTT connected | 2.855 s |
| MQTT SUBACK event | 2.956 s |

The time from Network READY to SUBACK was 788 ms in this particular boot, not a guaranteed performance bound. HTTP status requests continued successfully.

For a new check, use a separate client ID on the same broker and subscribe to `iot-edge/h563zi-test-8f31/telemetry` at QoS 0. Confirm receipt outside the board. The historical browser test used Mosquitto. Its timing and message counts do not validate this HiveMQ build.

Further tests: disconnect and restore Ethernet; use a deliberately unreachable broker; disable all telemetry for longer than keepalive and observe PINGREQ/PINGRESP; verify message receipt, buffer exhaustion, stack usage and active configuration behavior. These scenarios are not all verified by the final capture.

## 10. DNS and eventfd troubleshooting

**Cellular update, 14 December.** In the failed power-cycle capture, `Broker resolution failed: -101` occurs with a resolver timeout before MQTT connects. In other runs `MQTT connection failed: -128` followed successful resolution. These are different stages. Use the [USB and DNS test record](15_usb_validation.md) before changing broker settings. A local QoS 0 publish log alone cannot confirm delivery. See [chapter 17](17_network_manager.md) for active-session generation checks.

Before the successful test, DHCP obtained an address and the gateway responded to ICMP, but `zsock_getaddrinfo()` returned `-11` (`DNS_EAI_SYSTEM`) immediately and the shell DNS command returned `-22` (`EINVAL`). The debug boot log then showed:

```text
net_sock_svc: zvfs_eventfd failed (-12)
net_sock_svc: Socket service thread not running, service ... register fails.
net_dns_resolve: Cannot register dispatcher for DNS (-5)
net_dhcpv4: options_dns, failed to set resolve address: -5
```

The initial generated configuration had `CONFIG_ZVFS_EVENTFD_MAX=1`. The HTTP server and network socket service require eventfd resources. The socket service could not start, so the DNS dispatcher could not register, even though the DHCP DNS address was visible. Increasing eventfd capacity was the proposed correction, and the subsequent boot showed successful DNS resolution and MQTT connection without the earlier errors. The latest full archive has `CONFIG_ZVFS_EVENTFD_MAX=4` in `prj.conf`; the generated `.config` of the final build remains to be checked.

Useful diagnostics:

```text
net dns
net dns broker.hivemq.com A
net iface
net ping 10.134.104.208
```

`A` requests IPv4 address records. The gateway address above is from the test DHCP lease and will vary across networks. On Windows, `nslookup broker.hivemq.com` tests name resolution on the PC, not on the target.

For temporary debug logging:

```ini
CONFIG_NET_LOG=y
CONFIG_DNS_RESOLVER_LOG_LEVEL_DBG=y
CONFIG_NET_DHCPV4_LOG_LEVEL_DBG=y
```

Verify the generated configuration, not only `prj.conf`. Debug logging helps diagnosis but is not itself a repair.

## 11. Evolution toward event-driven operation

The current single-thread design is intentionally simple: socket input is event-driven, but outbound Zbus messages are checked after each socket wait. Normal idle message latency is up to roughly 500 ms, plus processing and network delay. Keepalive and runtime configuration are separate concerns from telemetry intervals.

A future implementation can retain the one-thread architecture while using a pollable eventfd or other supported bridge to wake the socket wait when Zbus data or configuration changes arrive. The poll timeout can derive from the next keepalive deadline. It must handle notification coalescing, lost-wake races, subscriber queue draining and disconnect cleanup. No such bridge is implemented or validated in this phase.

Other production priorities: TLS and certificate verification, authorization of inbound commands, configurable reliability and offline storage, bounded network operations, connection-state reporting, reconnect backoff and resource profiling.

## 12. Documentation scope

Run `python tests/mqtt/run.py` on Linux with GCC. The harness compiles the production event handler, poll loop and connection wait. It uses real local stream sockets with a simulated MQTT decoder, synthetic poll flags and a simulated clock. Run `python tests/managers/run.py` for the manager suite. These checks do not exercise Zephyr networking or a live broker.

On the board, verify subscription and delivery after modem restart and Ethernet failover. For the combined-event case use a controlled test broker that sends a rejection and immediately closes. Check for the actual refusal code when a complete CONNACK is available and confirm that only the next successful attempt subscribes. HTTP status does not expose MQTT session state. Reliable delivery and offline buffering remain outside this service.

## References

- [Telemetry Manager](06_telemetry_manager.md)
- [Configuration Manager](03_configuration_manager.md)
- [Zephyr 4.3 — MQTT](https://docs.zephyrproject.org/4.3.0/connectivity/networking/api/mqtt.html)
- [Zephyr v4.3.0 MQTT header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/net/mqtt.h)
- [Zephyr 4.3 — Zbus](https://docs.zephyrproject.org/4.3.0/services/zbus/index.html)
- [MQTT 3.1.1 standard, section 3.1.2.10](https://docs.oasis-open.org/mqtt/mqtt/v3.1.1/os/mqtt-v3.1.1-os.html)
- [Eclipse Mosquitto public test broker](https://test.mosquitto.org/)
