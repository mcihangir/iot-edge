# 16 — Network and modem management plan

> Historical baseline. See [Chapter 17](17_automatic_ecm.md) for the implemented managers and pending target validation.

**Design proposal for the next session.** Existing code stores network preferences and reopens a USB AT pipe. The route policy, automatic SIM checks and connection generation described below are pending.

## Ownership

| Owner | Existing behavior | Next responsibility |
|---|---|---|
| USB drivers | Enumeration, transfers, cancellation, carrier and virtual UART | Preserve hardware ownership. No route selection or service retries here. |
| Modem Manager | Start host, wait for Vendor Serial, maintain pipe, forward manual AT | Serialize AT transactions, check SIM and registration, manage modem-specific setup and bounded recovery. |
| Network Manager | Start DHCP on the initial default, filter events by current default, publish readiness | Discover adapters, select by policy, own default route, DHCP and usable DNS source. |
| MQTT and TCP clients | Own sockets and retry loops | Recreate their own sockets on a new connection generation. |
| Configuration Manager | Validate, store and restore service records | Supply a consistent policy snapshot after changes. |

Keep existing modules. Start with static contexts, one coalescing delayable work item for short network decisions and the existing modem worker. Never wait on DHCP, DNS, AT or a socket in a network callback or system workqueue. If a native operation can block or reenter a manager, separate that work before deployment.

## 1. Discover adapters and consume policy

Read `struct network_config` via `config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy))` after configuration restore. Lower enabled priorities win. Defaults are Ethernet 1, Wi-Fi 2 disabled and Cellular 3. Re-read after validated shell or HTTP changes. All disabled is valid. No additional JSON field is required for the first DHCP-only version.

Identify CDC-ECM by its configured device binding. Bind the onboard Ethernet separately. Both present Ethernet L2, and numbers may change. Ignore unrelated adapters. The current IPv4 interface capacity is two. Re-evaluate it, DNS capacity and the Wi-Fi association path before enabling a third adapter. Wi-Fi preferences alone cannot establish an association.

Register callbacks before the initial scan. Listen beyond the default interface. Coalesce notifications and rescan current link, admin status, address and policy. Preserve explicit link-loss edges so a rapid reconnect with the same IPv4 address cannot revive old sessions.

## 2. Select the default and manage DHCP

| Situation | Proposed decision |
|---|---|
| Cold start, one viable ECM link | Select ECM before starting its DHCP client. This follows the working manual order. |
| Higher-priority candidate has no lease | Keep the working route. Acquire a candidate lease without replacing the active DNS source. Apply a bounded acquisition deadline. |
| Better candidate becomes usable | Confirm route and DNS policy, then commit the change once. Avoid flip-flopping on carrier bounce. |
| Active link lost or preferred IPv4 removed | Invalidate the old session immediately, clear readiness and promote the best usable alternative. |
| Inactive adapter goes down | Clean up only its own state. Keep other clients running. |
| Nothing eligible | Stay disconnected. Stop manager-owned DHCP clients when disabled, wait for an event or bounded retry. |
| Lease renewal with the same session | Refresh metadata without forcing a socket reconnect unless a material path change occurred. |

Zephyr DHCP already responds to interface events. Inspect the active client state before issuing start, stop or restart. Track ownership per adapter. Preserve static addresses. Never globally flush ARP to recover a single adapter.

**DNS is a prerequisite for safe simultaneous leases.** The current build uses `CONFIG_NET_DHCPV4_DNS_SERVER_VIA_INTERFACE=n`. A candidate lease may replace the default resolver list before route promotion. Test per-interface DHCP DNS registration and selection on this Zephyr tree, or explicitly isolate DNS ownership. Until verified, avoid simultaneous uncontrolled reconfiguration. Test duplicate nameserver addresses on separate interfaces. DHCP bound and a usable local IP do not prove Internet reachability.

## 3. Publish a stable network contract

Preserve `network_manager_get_state()` and `network_manager_wait_ready()`. Keep DISCONNECTED, CONNECTING and READY. Define READY as local IPv4 configuration on a usable selected path. Track DNS and broker health separately.

Add a monotonically changing session generation to a consistent snapshot of active interface and state. Change it on loss or replacement, including same-IP reconnect. Clients must recheck the generation after blocking resolution/connect calls and while connected. Discard stale results and let each client close its own socket. Wake all consumers without consuming a shared single-reader event. Do not tear down a working connection on an unrelated adapter event.

## 4. Modem Manager

Retain one owner for all AT responses. After opening, probe with AT, wait for a final result with a finite deadline, then ATE0 and AT+CPIN?. Distinguish missing SIM, PIN required, temporary busy and registration in progress. Do not enter a PIN automatically. Use bounded retries and slow checks when absent. Leave manual shell access available by serializing submissions and handling unsolicited lines separately. Invalidate queued work and callbacks from the previous pipe on removal.

Keep modem status independent of the active route. A modem can remain registered while Ethernet carries traffic. Do not use a modem-internal ping as the test of Zephyr ECM connectivity. Preserve the SIM-free startup path.

## 5. Test order

Start with host tests for priorities, timeouts, stale events and disabled adapters. Use Ethernet and SIM-free hotplug to check independence. With SIM installed, run [the DNS investigation and resource checks](15_usb_validation.md), then failover/failback with real traffic. Include persisted config and runtime broker changes, HTTP availability after route changes, and a second restoration of the dependency archive. Refresh the release package only after recording the results.
