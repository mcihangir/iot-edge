# 17 — Network Manager

[Documentation](README.md) · [Modem Manager](16_modem_manager.md) · [Integration tests](18_automatic_ecm.md)

Network Manager selects the default interface, starts and stops its DHCP clients, binds DNS to the selected interface and signals local IPv4 readiness. A single delayable work item performs the selection. The modem worker owns the Telit data call. Each application client owns its socket.

## 1. Route selection

![Network Manager flow showing a cold DHCP start and a higher-priority probe while a working route remains active](assets/network_manager/selection.svg)

[Mermaid source](assets/network_manager/selection.mmd) · [Graphviz source](assets/network_manager/selection.dot)

The decision chart spans multiple events. The work item returns while DHCP is in progress. Link, address, DHCP-bound, modem and policy events schedule a rescan. An idle worker schedules another scan after 30 s. Earlier DHCP, retry, DNS and handover deadlines take priority. An immediate refresh remains event driven.

| Interface | Default policy | Eligibility |
|---|---|---|
| Ethernet | Enabled, priority 1 | STM32 Ethernet device from Devicetree, interface up |
| Wi-Fi | Disabled, priority 2 | Stored preference only. The current board has no managed Wi-Fi adapter. |
| Cellular | Enabled, priority 3 | ECM device from the driver name and instance 0, interface up, modem phase ECM_ACTIVE |

Lower numbers win. Interface numbers shown by the shell can change. A preferred IPv4 address is required. For a manager-owned DHCP client the lease must be bound, renewing or rebinding. An existing preferred static address can be used without starting a new DHCP client.

### Worked example

| Event | Selected route | What the worker does |
|---|---|---|
| Only ECM is up | ECM pending | Set ECM as default before starting DHCP. Publish CONNECTING. |
| ECM receives a lease | ECM | Install ECM DNS, publish READY and allow client connections. |
| Ethernet cable inserted | ECM | Probe Ethernet for up to 25 s. Keep the working route and DNS. |
| Ethernet DHCP times out | ECM | Stop the owned probe, wait 30 s before retrying Ethernet. |
| Ethernet has an address but lacks gateway or DNS | ECM | Keep the working cellular route. Retry a managed Ethernet lease after 30 s. |
| Ethernet obtains a lease with a gateway and DNS | Ethernet | Invalidate sessions, allow up to 2 s for TCP and MQTT cleanup, then promote Ethernet and replace DNS. |
| Cable removed | ECM pending | Clear application readiness. Reacquire an ECM lease if needed. A brief interruption is possible. |
| Both disabled | None for the application | Stop manager-owned DHCP and clear readiness. Zephyr may still expose a default device. |

### Planned interface changes

An Ethernet candidate must supply a nonzero IPv4 gateway and at least one nonzero DHCP DNS address before replacing a usable cellular route. A static Ethernet address with no staged DNS cannot preempt cellular. This rule only guards promotion. Cold start and actual loss still permit local IPv4 use. The checks do not test Internet connectivity. A captive portal, a broken uplink or blocked MQTT may still pass. There is no automatic switch back on broker rejection.

The manager removes READY and advances the generation once. An anonymous route reference protects cleanup. Each holder checks READY and generation after acquiring and releases exactly once, including on cancellation. The last release wakes the network work item. The old lease remains usable while the clients exit, up to 2 s. Work is rescheduled without blocking the system queue. If Ethernet disappears in the meantime, the manager can reuse the existing cellular lease. A physical loss on the active path skips the wait. Closing a socket does not guarantee that the TCP stack has finished retransmissions.

### Stale socket cleanup

The application enables `CONFIG_NET_CONTEXT_LINGER=y`. When the route generation changes, each worker calls `service_prepare_close()` on its open socket before `zsock_close()` or `mqtt_abort()`. MQTT retains ownership and the worker skips descriptors already released by the library. The helper requests SO_LINGER with zero seconds so an established connection closes with a reset instead of waiting for FIN retransmissions. Unsent bytes can be discarded.

A same-generation close keeps the original behavior. If setting the option fails, the worker logs a warning and still closes the socket. Already queued frames and sudden loss can still cause errors. The Linux loopback checks in `python tests/managers/run.py` exercise the helper using Linux socket aliases. Check for `CONFIG_NET_CONTEXT_LINGER=y` in build/zephyr/.config before the target test.

On hardware, check for missing gateway messages after a route change. Verify that the new default, DNS binding, SUBACK and subscriber traffic agree. Also try Ethernet with DHCP but no gateway, unplug it during the switch, and repeat in the opposite direction.

## 2. DHCP and DNS ownership

The application sets `CONFIG_NET_DHCPV4_OPTION_CALLBACKS=y` and `CONFIG_NET_DHCPV4_OPTION_DNS_ADDRESS=n`. The latter disables the built-in writer. The application captures DHCP option 6 on ACK and keeps up to two IPv4 nameservers per adapter. Only the selected link supplies resolver entries.

For ECM, prefer the active modem context's DNS list. The resolver reports these application-provided addresses as manual. Use DHCP option 6 if the modem supplies no usable IPv4 DNS. Ethernet always uses its own DHCP data. No server is hardcoded or persisted. There is no automatic switch on a query timeout when context addresses exist.

When the route or source changes, `update_dns()` removes the previous interface and source binding before binding the selected addresses through `dns_resolve_reconfigure_with_interfaces()`. The order matters when both links advertise the same server IP. Resolver configuration errors schedule another attempt after five seconds. A link loss flushes the affected interface's IPv4 neighbor cache.

**READY means local IPv4 is available.** DNS, WAN reachability and broker connectivity need separate verification. An empty server list or failed resolver update can coexist with READY. The earlier power-cycle DNS timeout remains an open hardware investigation.

## 3. Connection lifetime

![A selected path change invalidates the old generation and clients replace their own sockets](assets/network_manager/generation.svg)

[Mermaid source](assets/network_manager/generation.mmd) · [Graphviz source](assets/network_manager/generation.dot)

`network_manager_generation()` changes on invalidation of a selected route. A DOWN and UP pair can be coalesced into one scan. Loss flags preserve the transition so a reattached interface with the same IP still invalidates stale work. An unrelated adapter event or ordinary same-address renewal leaves the current generation intact.

| API or client | Contract |
|---|---|
| `network_manager_get_state()` | Returns DISCONNECTED, CONNECTING or READY. |
| `network_manager_wait_ready()` | Waits for the shared readiness event. Returns -EAGAIN on timeout. |
| `network_manager_route_acquire()` / `network_manager_route_release()` | Hold a route for bounded handover. There is no service ID or per-service event bit. |
| `network_manager_generation()` | Compare the saved generation during I/O and retry. A service waits on its own config event in slices of at most 500 ms. |
| [MQTT](../src/services/mqtt/mqtt_client.c) | Checks generation and configuration around DNS, connection and publication. Blocking calls can finish before stale results are rejected. |
| [TCP](../src/services/tcp/tcp_client.c) | Checks the session during non-blocking connect and I/O, then closes its own socket when stale. |

## 4. First target run

Start with Ethernet disconnected and a provisioned SIM. Confirm the saved policy, then let the managers select the route and acquire DHCP automatically. Manual default selection or DHCP commands would obscure the result.

```text
config get network
modem
net iface
net dns
```

If ECM_ACTIVE appears but the interface stays down, inspect USB carrier notifications. If the interface is up without IPv4, check the DHCP start log and 25-second deadline. If READY appears but MQTT fails, compare the logged DNS interface with the actual default, then separate DNS resolution from broker connection and subscriber delivery.

[Implementation](../src/network/network_manager.c) · [Public API](../include/network_manager.h) · [Configuration](14_network_config.md) · [USB validation record](15_usb_validation.md)
