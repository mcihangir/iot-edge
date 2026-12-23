# Service isolation and recovery

19 December 2026 · NUCLEO-H563ZI · base archive iot-edge(7).zip

## Ownership

Network Manager manages interfaces, routes, DHCP, DNS, readiness and the route generation. The public header no longer imports config IDs. The manager has no per-service wake bits, socket calls, subscriber list or protocol switch. Config Manager signals its own consumers. Only policy changes request network and modem re-evaluation.

A service can simply wait for READY and track generation. A service that needs a grace period takes an anonymous route reference, rechecks readiness and generation, and releases it exactly once after cleanup. A planned move withdraws READY, advances generation and keeps the old lease for at most 2 s. Physical loss skips the wait. An abandoned reference cannot prevent promotion indefinitely, but would cause later promotions to wait up to the cap. Each service owns its socket. Zero linger on stale sockets can discard unsent bytes. No new application thread, queue or application heap allocation was added.

The default interface is reconciled every 30 s or sooner on events or deadlines. A missed persistent DOWN can self-correct. A complete down/up cycle hidden between scans with the same IP might remain invisible. READY denotes local IPv4 availability. Upstream outages alone do not change route policy. The config and modem DNS snapshots used by the system workqueue use nonblocking locks. A busy snapshot schedules a retry after at most 1 s under normal scheduling.

## Session changes

| Path | Behavior |
|---|---|
| Retry | Start at the configured interval, double after failures up to 60 s. A configured base over 60 s stays unchanged. Reset after 30 s active, cancellation or route change. Config events interrupt the delay. Generation is checked in slices of 500 ms. |
| TCP and MQTT | Request TCP keepalive with 60 s idle, 15 s spacing and 3 probes. Check target warnings for unsupported options. |
| MQTT | The existing 10 s CONNACK timer starts after mqtt_connect returns. DNS and initial TCP connection still depend on Zephyr. After CONNACK request a 5 s socket send timeout. It limits an individual send when supported, not total publish time. |
| Subscription | Wait up to 10 s for message ID 1 and one granted QoS 0 before enabling outbound telemetry. Sites denying subscriptions will no longer run as publish-only clients. |
| Input | At most 255 payload bytes, partial nonblocking reads with a 5 s total deadline. Skip new headers until completion. PINGRESP deadline is max(5 s, configured keepalive) after observing a pending ping. Timers are checked on poll cycles. |
| Zbus | Flush and enable under a bounded channel claim. Disable and drain on disconnect. Shared buffers remain finite. Telemetry counts publication errors and reports the first and every hundredth. No offline persistence. |
| Startup | HTTP and digital I/O errors do not prevent other initializers. A PWM write failure stops only the ramp thread. Main requests network startup once and returns after the other initializers. The existing network work item registers callbacks and retries DHCP DNS registration after 30 s on failure. Successful registration continues directly into route selection. An initial scheduling error is logged by main. Missing modem devices, backend and USB initialization retry on the modem thread. Config init failure remains fatal. |

## Watchdog qualification

The default build leaves automatic resets off. Build the separate software task watchdog profile only for supervised qualification.

```powershell
west build -p always -b nucleo_h563zi -d build-watch . -- -DEXTRA_CONF_FILE=progress-watch.conf
```

Four channels cover network scans, active modem sessions and TCP and MQTT attempts. Each has a 180 s deadline and the default timeout handler can reboot the board. Idle service waits, reconnect backoff, USB device arrival, telemetry and HTTP have no separate channel. A feed confirms worker progress, not successful connectivity. Channel allocation errors are logged. If hardware fallback is configured separately, provide an enabled watchdog0 alias and validate the hardware timeout range. Hardware fallback is not enabled by this package. Test a deliberate stall on a bench unit, check the reboot cause and rule out resets with the modem absent, services disabled and servers offline.

## Target acceptance

1. Verify dependency revisions, build pristine and compare RAM, flash, socket contexts and thread stack high-water marks against the previous image.
2. Verify configuration, DNS, SUBACK, actual telemetry reception and TCP framing. Deny a subscription and stall a partial payload. Check recovery and that the other worker continues.
3. Alternate Ethernet and ECM under traffic. Remove Ethernet during promotion, disconnect USB during traffic and return with the same IP. Confirm route selection, socket cleanup and DNS source. Inspect gateway errors.
4. Hold DNS, broker and TCP peers offline. Check bounded retry and prompt recovery on config or route changes. Saturate the shared pool and check publication error logs and recovery.
5. Run a 72-hour soak followed by a week of mixed traffic. Compare stack margins, buffers, open sockets and resets. No claim of hardware acceptance follows from host simulation.
