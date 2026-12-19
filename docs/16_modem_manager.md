# 16 — Modem Manager

> **19 December 2026 update** — [Current service isolation, recovery and target tests](20_service_isolation.md). This update supersedes older retry, startup and service coordination examples.

[Documentation](README.md) · [Network Manager](17_network_manager.md) · [Integration tests](18_automatic_ecm.md)

The modem worker manages the Telit LE910C4-WWX data session on USB composition 1bc7:1033. It opens the AT pipe, checks the SIM and packet registration, reconciles CID 1 and reports whether ECM is active. Network Manager then checks carrier and IPv4 separately.

**Operating policy.** With cellular enabled, the worker can start a billable data session even while Ethernet carries application traffic. The firmware accepts roaming. To prevent automatic calls, disconnect modem power, run `config set network cellular.enabled false` and verify the saved setting before reconnecting.

## 1. From USB detection to a data call

![Modem Manager flow from pipe open through SIM, registration and profile verification to ECM active](assets/modem_manager/session.svg)

[Mermaid source](assets/modem_manager/session.mmd) · [Graphviz source](assets/modem_manager/session.dot)

The diagram follows the successful path and common waits. Transport or profile command failures can also enter RETRY. USB closure at any step ends the current session.

| Shell state | Meaning and next action |
|---|---|
| OFFLINE | No current session. Wait for Vendor Serial and reopen after closure. |
| PROBING | Verify `AT`, disable echo with `ATE0` and enable numeric errors with `AT+CMEE=1`. |
| DISABLED | The policy disabled cellular. Shut down an existing ECM call and recheck after 30 s. |
| SIM_ABSENT / SIM_LOCKED | SIM missing or PIN/PUK required. Recheck after 30 s. No automatic PIN entry. |
| SIM_WAIT | SIM busy, unrecognized or temporarily inaccessible. Recheck after 5 s. |
| REGISTERING | Packet registration pending. Check again after 5 s. |
| PROFILE | Inspect or reconcile APN, authentication and session state. |
| PROFILE_ERROR | Missing or unsupported credentials. Recheck after 60 s or a policy edit. |
| DATA_READY / STARTING | The checks passed and a new call is needed. These states may appear only in logs. |
| ECM_ACTIVE | The modem reported an enabled ECM session. Repeat checks in 30 s. |
| RETRY | Ordinary transaction failures use three short retries at 1.5 s, then 30 s. |

## 2. Decisions that affect modem settings

| Question | Decision in the worker |
|---|---|
| Is the SIM usable? | Require `+CPIN: READY`. A successful AT probe alone cannot establish this. |
| Is packet service registered? | Accept `AT+CEREG?` status 1 or 5. For an unregistered answer or modem error, try `AT+CGREG?`. A circuit-only CREG result is insufficient. |
| Does CID 1 match? | Read `AT+CGDCONT?`. Keep an exact APN match with IP or IPV4V6. A missing CID, different APN or incompatible type requests `AT+CGDCONT=1,"IP","<apn>"`. A malformed CID 1 record aborts this attempt. |
| Does authentication match? | Read `AT#PDPAUTH?`. Modes none, PAP and CHAP map to 0, 1 and 2. Reapply authenticated credentials on a new pipe or changed profile because password read-back is unavailable. |
| Is the session already active? | Read `AT#ECM?`. Keep a matching active session. Before a conflicting write, request `AT#ECMD=0`. Verify changed fields and recheck SIM and registration. |
| Is a call needed? | Send `AT#ECM=1,0` and verify `#ECM: 0,1`. If the session already matches, skip DATA_READY and STARTING. |

Only CID 1 is managed. Confirm that the SIM uses this context before connecting. A provisioning change can disrupt a live session. Send related settings in one [network PUT](14_network_config.md) to avoid intermediate profiles. Double quotes and backslashes in PAP/CHAP credentials prevent activation.

## 3. AT transaction ownership

![Manual and automatic commands serialized by one worker, with final response, timeout and disconnect handling](assets/modem_manager/transactions.svg)

[Mermaid source](assets/modem_manager/transactions.mmd) · [Graphviz source](assets/modem_manager/transactions.dot)

**Zephyr integration.** The application uses Modem Pipe and the asynchronous UART backend. It implements response framing in C and does not call the Zephyr Modem Chat API or use Zephyr SMF. The copies under `usb-lifecycle-analysis/` are dependency snapshots. The application build includes [at_client.c](../src/connectivity/cellular/at_client.c) and [modem_manager.c](../src/connectivity/cellular/modem_manager.c).

- `modem_worker()` initializes USB once. `run_session()` owns the open pipe and checks the latest policy revision.
- `reconcile()` runs one automatic check. `exchange()` waits for a final response. `receive()` and `parse_line()` assemble fragmented input. The 320-byte line buffer discards oversized lines.
- The shell can queue one pending manual request. A second pending request returns `-EBUSY`. Automatic and manual transactions use the same owner.
- Query timeout is 3 s. ECM shutdown allows 30 s. ECM startup and manual requests allow 60 s. After a timeout the worker drains late data for one second. Very late replies remain ambiguous.
- The parser drops idle unsolicited lines. It has no general URC dispatcher. Avoid commands that change echo, response format or data mode. Pipe closure clears queued work.

### CID 1 DNS discovery

After confirming ECM, the worker requests `AT+CGCONTRDP=1` before publishing ECM_ACTIVE. It accepts at most two distinct IPv4 DNS addresses from fields six and seven of CID 1. A missing or invalid response leaves the DHCP fallback available. A timeout still drains late data. While the list is empty, the next health check retries discovery. A valid pair or single address is cached until the manager leaves ECM_ACTIVE. An undetected in-place PDP update is not a refresh trigger.

Manual `AT+CGPADDR=1` and `AT+CGCONTRDP=1` no longer trigger a full profile check on their own. A timeout still requires resynchronization.

## 4. Bench diagnosis

Run these one at a time, waiting for each final result.

```text
modem
config get network cellular.apn
AT+CPIN?
AT+CEREG?
AT+CGDCONT?
AT#PDPAUTH?
AT#ECM?
```

If `modem` shows a ready pipe and SIM_WAIT, start with CPIN. If ECM_ACTIVE appears without a lease, continue with [carrier, DHCP and DNS checks](17_network_manager.md). A successful manual command submission confirms queue acceptance only.

[Public API](../include/modem_manager.h) · [Shell adapter](../src/shell/shell_modem.c) · [USB baseline](13_cellular_modem_integration.md)
