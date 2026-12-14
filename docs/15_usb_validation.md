# 15 — USB regression record and DNS investigation

14 December 2026 · NUCLEO-H563ZI · Telit LE910C4-WWX · Zephyr v4.5.0 with local USB changes

**Release decision.** Keep the current USB changes as a development baseline. The latest SIM-free run confirms repeated enumeration and pipe reopening. Active ECM traffic after the final controller changes, cold modem restart with DNS recovery, long-duration resource use and a build restored from the archive are still open.

## Fault signatures and corrective work

| Failure | Evidence | Change and remaining risk |
|---|---|---|
| Multi-packet bulk OUT | Short traffic worked while larger frames failed. HAL advanced the toggle without matching the next PID. | 08 updates DATA0/DATA1 after ACK. Test a NAK after a partial OUT separately. |
| ECM teardown | An earlier disable fault had BFAR `0x8` and PC `0x08013908`. Class slots and callbacks could outlive the attached device. | 07 and 11 isolate slot ownership, cancel asynchronously and discard old-session completions. Do not decode this PC using a later ELF. |
| Host enable fault | Unmapped URB warning, BFAR `0x0`, PC `0x08057db0`, LR `0x0803b159`. The matching ELF places the write in `USB_ReadPMA` at LL line 3306 called from HCD IN line 3859. R1 was zero. | 12 rejects unmapped directions before channel masking and checks non-empty IN buffer bounds. The exact bad channel number was not captured. No LL edit. |
| Physical unplug error burst | `0x87` bulk IN showed ErrCnt up to 128 in milliseconds before removal. `0x83` handles AT RX. | 13 closes admission at disconnect and delays the next failed-channel IN request. 14 releases the copied RX packet if enqueue loses the disconnect race. Active ECM still needs repetition. |
| Pipe reopening | Opening USB serial can precede the first valid AT response. An RX error may precede physical removal. | 09 and 10 coordinate cancellation, UART buffer release and close. Automatic AT verification is future work. |

BFAR records the attempted data address. PC identifies the instruction. LR indicates the return site. The interrupted thread was `shell_uart` in the second failure. The exception occurred in interrupt context. The last printed ARP message in an earlier failure does not identify the failing instruction.

Retain the exact build ELF, map, generated configuration, source revisions and serial output together. In the reported sysbuild layout the ELF is `build/primary/zephyr/zephyr.elf`. With the matching SDK tools on PATH, for the second capture only:

```powershell
$elf = '.\build\primary\zephyr\zephyr.elf'
arm-zephyr-eabi-addr2line -a -f -i -e $elf 0x08057db0 0x0803b154
arm-zephyr-eabi-objdump -d -S --start-address=0x08057da0 --stop-address=0x08057dc0 $elf
```

The second address is the decoded caller instruction in that image. Rebuilds can move every address.

## Evidence by capture

Identifiers refer to the timestamps in the original pasted text filenames. The underlying logs are not bundled. Counts refer to visible lines. Some older captures dropped log messages. Do not combine these runs as a single firmware qualification.

| Capture | Setup | Observation |
|---|---|---|
| 095459 | After HAL guard | Five software host cycles. Seven visible resolutions succeeded. No repeated fault. One physical sequence ended before carrier UP. |
| 100750 | Modem power interrupted | Pipe reopened at 16:17.485, carrier UP at 16:30.409 and lease at 16:30.426. Four DNS queries timed out. |
| 101032 | Continuation and rapid host cycling | Six further resolution failures before host disable at 18:34.289. At 18:40.371 DHCP bound, 18:42.527 DNS succeeded, 18:43.651 SUBACK arrived. Nine actual software cycles. Duplicate commands excluded. |
| 101322 | Powered Type-C unplug/replug | Excluding the initial software cycle, six physical reattachments and six leases. All seven visible lookups succeeded. One interval was too short for a query. Error bursts on removal. |
| 110018 | Reduced logging | Three host cycles, four successful resolutions, three SUBACKs, eight local publish logs. No debug lines or dropped-message markers. |
| 173230 | Final UHC/ECM changes, SIM absent | 14 removals, 15 detections including boot, 15 pipe opens, 14 closes, 15 ECM probes. Carrier remained DOWN. Two `0x83` ErrCnt4 / RX -5 pairs each preceded removal by 200 ms. No observed fault, unmapped warning or dropped-message marker. |

The final capture has 18 AT/ATE0 submissions and 14 visible OK lines. One submission occurred with the pipe closed. Early attempts after two attachments had no visible immediate result. Without transaction IDs, the log cannot assign every OK to a command. No conclusion about active bulk IN reliability follows from a DOWN carrier.

## DNS remains unresolved

The local ECM MAC ended in B0. The peer changed between sessions. B1 appeared in both failing and successful runs. The gateway answered ARP and its learned address matched the received frames. Flushing ARP alone did not restore DNS. During another failure, TCP to 1.1.1.1:443 succeeded. The separate private TCP endpoint also timed out during successful MQTT sessions, so it is unsuitable as a connectivity gate.

The failed run recorded queries 62117, 53450, 2728 and 65514, each with a two-second timeout. Source port changes are visible. Ethernet header preparation does not establish USB OUT completion. No corresponding UDP/53 receive line was visible. Repeated failures extended well past the initial carrier transition. A fixed startup delay is not a demonstrated remedy.

| Next observable boundary | Interpretation if absent |
|---|---|
| Fresh A query and chosen interface, DNS server and source port | Check cached answer, resolver readiness, active route and DNS source. |
| ECM TX slot accepted and bulk OUT completion, matched by transaction ID | Check queue pressure, cancellation, USB completion status and session change. |
| Matching bulk IN response from source port 53 | Check the receive path and gateway DNS forwarding. A successful USB OUT only confirms transport completion. |
| Native IPv4/UDP delivery and resolver dispatch | If RX exists, inspect frame bounds, allocation, checksum, binding and dispatcher pairing. |
| Broker resolution then CONNACK and SUBACK | Separate post-resolution MQTT failures from DNS timeouts. |

Use bounded per-session counters or a short diagnostic build. Do not log payloads or credentials. Repeat under the same SIM, APN and broker conditions with a powered cable reconnect as control. No automatic host reset, hard-coded MAC, public DNS override or resolver patch was added.

## Acceptance before release

1. Preserve original dependency revisions and verify an offline replay. Build the corresponding application from a pristine directory and archive the ELF.
2. With SIM absent, alternate quick unplug, software disable and power interruption. Check balanced pipe closure and completion ownership, including disconnect during open and an outstanding AT TX.
3. With SIM active, repeat during bidirectional traffic and transfers at 63, 64, 65 and multiple packet lengths. Verify independent delivery, DHCP loss/reacquisition and MQTT subscription after each full cycle.
4. Compare idle baselines after queues drain. Record USB transfer and buffer usage, network pool availability, socket/FD counts, thread stack headroom and failed allocations. Separate retained pools, TCP teardown timers and actual monotonic growth. A crash-free log cannot establish leak freedom.
5. Repeat with onboard Ethernet and a second DHCP source when present. Test the USB device role separately on builds that use it. The UART backend and HAL changes have wider scope than Telit alone.

[Controller](12_usb_host.md) · [Cellular integration](13_cellular_modem_integration.md) · [Manager design](16_manager_roadmap.md)
