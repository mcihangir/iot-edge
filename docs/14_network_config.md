# Network configuration

This revision stores selection preferences. Network Manager still uses its existing default interface logic. Editing a preference does not switch routes, start Wi-Fi or reconnect MQTT.

The root version remains 1. CONFIG_NETWORK_POLICY is appended to the ID enum so the existing event bits are preserved. Read the typed struct with config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy)) where policy is a struct network_config. No new thread or dynamic allocation is required.

| Interface | Enabled | Priority |
| --- | --- | --- |
| ethernet | true | 1 |
| wifi | false | 2 |
| cellular | true | 3 |

Priorities are integers from 1 through 255. Smaller values take precedence. Enabled interfaces must have distinct priorities. Disabled interfaces retain a valid priority. All three can be disabled. There is no DHCP field. The policy does not change the live network status endpoint.

## Shell and persistence

```sh
config show
config get network
config get network ethernet.priority
config set network cellular.priority 4
config get network cellular.priority
```

Reset the board. With persistent configuration enabled, expect 4. Try setting cellular.priority to 1 with Ethernet enabled at 1. Expect rejection and a retained value of 4. Restore the original value after testing. Use an unused priority temporarily when swapping two enabled links in the shell. Whole-service reads have a 256-byte shell buffer. Read individual fields for larger records.

## HTTP and web

GET /api/v1/config/network returns the policy without a network wrapper. The Network form sends only changes. To exchange two priorities atomically send this PUT body to the same path with application/json.

```json
{"ethernet":{"priority":3},"cellular":{"priority":1}}
```

Expect 204, then verify both values and untouched fields by GET. Invalid priority or enabled collision returns 400. The resource buffer is 512 bytes including the terminator. A request of 512 bytes or more returns 413. A successful save replaces only iot_edge/v1/network. Firmware defaults apply until a record is saved.

## Verification scope

Host checks passed with GCC, AddressSanitizer and UndefinedBehaviorSanitizer using substitute Zephyr APIs, json-c and memory-backed persistence. These exercised the application descriptors, manager, shell callbacks and extracted HTTP GET/PUT handlers. Cases included unchanged writes, restore, rollback, malformed field paths, a split request and overflow. Leak detection was unavailable. No native Zephyr build, target NVS write, physical route transition or USB stress test was performed.

Run `node tests/network_config/form_test.cjs` from the application root for form and partial update tests using simulated DOM and HTTP. The optional Python Playwright test in the same folder requires Chromium and remains unverified. On hardware, build the application in the existing patched workspace, verify shell and HTTP read-back after reset, check stack headroom and confirm existing MQTT and TCP records remain unchanged.


## Integration checkpoint · 14 December 2026

The stored priorities remain preferences. Neither AT readiness nor a policy write currently initiates an interface switch. The proposed [runtime design](16_manager_roadmap.md) preserves this schema. Confirm the effective NVS record, then verify actual default selection and service reconnection separately.
