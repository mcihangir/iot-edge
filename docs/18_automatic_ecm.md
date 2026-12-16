# 18 — Automatic ECM integration and target validation

[Modem Manager](16_modem_manager.md) · [Network Manager](17_network_manager.md)

Target hardware is NUCLEO-H563ZI and LE910C4-WWX, VID/PID 1bc7:1033. The baseline is application 2346cf2 plus the cellular configuration update and the existing patched Zephyr 4.5.0 tree. Keep the existing dependency checkouts. Do not replay patches on a patched workspace.

## Package baseline

Use the full source archive for a fresh application checkout. The changes archive overlays the clean HiveMQ MQTT release or its subsequent route-switch update. Both contain the same final application changes. Keep the existing dependency set on a patched workspace. See [release handoff](HANDOFF.md).

## Operating assumptions

The application manages CID 1, DID 0. Cellular enabled means an automatic data call even while Ethernet is preferred. Registration on a roaming network is accepted and can incur charges. To avoid a call, disconnect modem power and disable cellular before connecting the modem. Verify the restored profile with `config get network`. Saved NVS fields take precedence over firmware defaults. A cellular disable requests ECM shutdown. A route switch alone leaves the modem session available for fallback. No automatic SIM PIN entry, USB composition change, radio reset or host power cycle is issued.

The configured profile can change the modem's stored CID 1 settings. Ensure CID 1 is the intended data profile for the SIM. Other contexts such as IMS are left untouched. An APN mismatch or an IPv6-only context requests an IP context. An existing matching IP or IPV4V6 context is retained. An empty APN is sent as an empty string. Firmware or carrier restrictions may prevent changing a live LTE profile. The application stops on a failed write and retries later.

## Modem worker

1. Wait for Vendor Serial, open the existing pipe and verify AT, ATE0 and AT+CMEE=1. The shell command `modem` shows transport and data state separately.
2. Check AT+CPIN?. SIM_ABSENT and SIM_LOCKED use a 30-second recheck. SIM_WAIT and REGISTERING use five seconds. No PIN attempts are made.
3. Read AT+CEREG? for EPS registration. If unavailable or unregistered, read AT+CGREG? for packet registration. Accept status 1 or 5. Circuit registration alone does not qualify.
4. Read AT+CGDCONT?, AT#PDPAUTH? and AT#ECM?. Shut down a conflicting ECM session with AT#ECMD=0 before writing. Read back APN and authentication after a change and check registration again. Authentication modes none, pap and chap map to 0, 1 and 2. PAP and CHAP require both credentials. Double quotes and backslashes in credentials are unsupported. The modem omits the password in read-back, so reapply authenticated profiles once per new pipe or changed profile. Missing authentication status for an existing matching profile fails closed.
5. Publish DATA_READY and STARTING before AT#ECM=1,0 when a call is needed. Require AT#ECM? to report #ECM: 0,1. Reuse an existing session when its profile matches. An active modem still needs ECM carrier and preferred IPv4 for the application to become READY.
6. Recheck healthy sessions every 30 seconds and on configuration events. Retry transaction failures three times with a short delay, then use a longer interval. A disconnect discards the pending manual request and invalidates the session. An in-flight operation cannot be undone. A changed policy prevents subsequent steps from using the old snapshot.

One worker owns RX and command completion. Manual requests have one pending slot. They can wait behind automatic transactions. Only line-oriented commands with standard final responses are supported. Avoid changing echo, result codes or data mode. Idle unsolicited lines are discarded. Recovery after a timeout includes a one-second drain but cannot uniquely identify arbitrarily late AT replies. Manual commands and HTTP settings can disclose credentials via shell echo, history or unencrypted traffic. Use a trusted bench network and test credentials.

## Route selection and DNS

One delayable work item listens for interface up/down, IPv4 add/delete and DHCP bound. The STM32 Ethernet device comes from Devicetree and the ECM driver name comes from Kconfig. Interface indexes are not fixed. Wi-Fi is stored only. No hardware or driver is configured here.

On cold start select the eligible default before DHCP. A probe has 25 seconds to acquire a lease followed by a 30-second cooldown. A better candidate can acquire an address without replacing the working default. Ethernet needs gateway and DHCP DNS to preempt cellular. On a planned switch allow up to 2 s for TCP and MQTT attempts to finish before releasing the former managed lease. Physical loss skips this wait. Disabling all links stops managed DHCP and clears application readiness. Zephyr may still report a default device. The application does not remove external static addresses.

DHCP option 6 is captured separately on ACK for each link. The built-in DHCP DNS writer is disabled. Promote up to two nameservers with dns_resolve_reconfigure_with_interfaces. On ECM prefer dynamic CID 1 DNS from AT+CGCONTRDP=1 and fall back to option 6 when unavailable. Remove old source bindings first, including when server addresses match. DNS failures are logged separately. READY describes local IPv4 connectivity only. The resolver and socket dispatcher remain Zephyr components.

Loss, replacement and same-IP reattachment invalidate the route generation. MQTT checks the generation after resolution, around connect and while publishing. TCP checks it in connect and I/O paths. Each client owns its socket. Blocking DNS and MQTT calls may finish before cancellation is observed. Config changes wake retry waits. These managers do not use dynamic allocation or add a thread. Modem stack is 4096 bytes, system workqueue stack 3072 bytes. Measure headroom under load.

## Verification

Run from the application root on Linux with GCC, ASan, UBSan, Python 3 and Node.js.

```sh
python3 tests/managers/run.py
python3 tests/mqtt/run.py
node tests/network_config/form_test.cjs
```

The host suite includes the manager sources and extracts the two client guards. It models fragmented AT input, timeout, SIM states, roaming, profile mismatch, CHAP, queued manual commands, stale settings, USB loss, priority, DHCP timeout, DNS interface replacement and 100 software session cycles. The simulated clock, synchronous event calls and resolver doubles cannot test Zephyr scheduling, live RF service, USB transfers, resolver packets or stack usage. Leak detection is disabled.

### Target checklist

Use a pristine build on the existing patched workspace. Do not run manual DHCP start or default selection during acceptance.

```sh
west build -p always -b nucleo_h563zi -d build .
```

1. Boot with Ethernet unplugged and a valid SIM. Confirm the effective APN and credentials before allowing a data call. Expect PROBING, PROFILE, DATA_READY, STARTING, ECM_ACTIVE for a new session. A reused call skips the start stages.
2. Check `modem`, `AT+CPIN?`, `AT+CEREG?`, `AT+CGDCONT?`, `AT#PDPAUTH?`, `AT#ECM?`, `net iface` and `net dns`. Redact user identifiers from logs. Expect an ECM lease, DNS interface and READY. Verify actual MQTT delivery at a subscriber.
3. Insert Ethernet. Verify that the active cellular path survives Ethernet DHCP without a gateway or DNS. With both present, verify that closing clients keep the old lease until release or the two-second bound. Check for old-interface ARP errors under traffic. Remove Ethernet and check ECM reacquisition, a new generation and fresh MQTT and TCP connections. Repeat with no Ethernet DHCP server.
4. Test cellular disable, both disabled, reversed priorities, SIM removed, PIN locked, modem power loss during startup and reattachment with the same address. Confirm Ethernet remains usable during modem outages. Test configuration changes from a separate reachable interface.
5. Compare net dns with the last two IPv4 DNS fields in AT+CGCONTRDP=1. Confirm the CID1 source log, broker resolution, CONNACK, SUBACK and subscriber receipt after a power cycle. Switch to Ethernet and verify removal of cellular addresses. Return to ECM and repeat after reconnecting USB. A DHCP lease alone cannot confirm end-to-end connectivity.

## References

- Telit LE910Cx Software User Guide Rev. 17, sections 5.3.7 and 5.5.1.2, pages 72–73 and 126.
- Telit LE910Cx AT Commands Reference Guide 80502ST10950A Rev. 18, sections 3.2.2.73 and 3.16.1. Device firmware acceptance of authentication commands remains to be checked.
- Telit Modules Linux USB Drivers User Guide Rev. 20, composition table 0x1033.
- Prior Zephyr analysis snapshot, dhcpv4/dhcpv4.c, dns/resolve.c, ip/net_if.c and net-headers. Verify the generated configuration and local dependency revisions during target build.
