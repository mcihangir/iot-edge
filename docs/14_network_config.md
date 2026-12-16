# Network configuration

The live selection policy and cellular configuration are described in [automatic ECM management](18_automatic_ecm.md).

The root version remains 1. CONFIG_NETWORK_POLICY is appended to the ID enum so the existing event bits are preserved. Read the typed struct with config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy)) where policy is a struct network_config. No new thread or dynamic allocation is required.

| Interface | Enabled | Priority |
| --- | --- | --- |
| ethernet | true | 1 |
| wifi | false | 2 |
| cellular | true | 3 |

Priorities are integers from 1 through 255. Smaller values take precedence. Enabled interfaces must have distinct priorities. Disabled interfaces retain a valid priority. All three can be disabled. There is no DHCP field. The policy does not change the live network status endpoint.

## Stored Wi-Fi profile

The nested `wifi` object adds `ssid`, `password` and `security` to the existing policy. Only Ethernet and cellular participate in live selection. See [limits, shell examples and password handling](19_credentials.md).

## Cellular profile

Validated profile updates wake the modem worker. Changing credentials or APN can interrupt connectivity. Use one HTTP PUT for a complete update.

| Path under network | Default | Accepted values |
| --- | --- | --- |
| cellular.apn | `internet` | Empty or up to 100 ASCII bytes. Each label is 1–63 letters, digits or internal hyphens. Separate labels with dots. |
| cellular.username | empty | Up to 63 UTF-8 bytes, without ASCII controls |
| cellular.password | empty | Same limits. Eight asterisks are reserved. |
| cellular.authentication | `none` | `none`, `pap`, `chap` |

The limits are application choices. Escaping can reduce the usable string size in Zephyr. Fields can be staged independently, including when cellular is disabled. Changing authentication does not erase credentials. Older v1 records retain their existing priorities and inherit missing fields from defaults.

Use test credentials on a trusted network. The existing HTTP transport and NVS records are unencrypted. Shell input may appear in terminal echo or history. Public JSON and field reads return `********` for a configured password and an empty string otherwise. The typed C API and persistence layer retain the actual value. Never log the full typed profile.

## Shell and persistence

```sh
config show
config get network
config get network ethernet.priority
config set network cellular.priority 4
config get network cellular.priority
config set network cellular.apn iot.example
config set network cellular.username demo
config set network cellular.password test-only
config set network cellular.authentication pap
config get network cellular.password
```

Reset the board. With persistent configuration enabled, expect 4. Try setting cellular.priority to 1 with Ethernet enabled at 1. Expect rejection and a retained value of 4. Restore the original value after testing. Use an unused priority temporarily when swapping two enabled links in the shell. Whole-service reads have a 1024-byte shell buffer. Read individual fields for larger records.

## HTTP and web

GET /api/v1/config/network returns the policy without a network wrapper. The Network form sends only changes. To exchange two priorities atomically send this PUT body to the same path with application/json.

```json
{"ethernet":{"priority":3},"cellular":{"priority":1}}
```

Expect 204, then verify both values and untouched fields by GET. Invalid priority or enabled collision returns 400. The resource buffer is 1024 bytes including the terminator. A request of 1024 bytes or more returns 413. A successful save replaces only iot_edge/v1/network. Firmware defaults apply until a record is saved.

For a profile update use the same endpoint and a nested partial body.

```json
{"cellular":{"apn":"iot.example","username":"demo","password":"test-only","authentication":"chap"}}
```

Omit the password or send the mask to preserve it. Send `{"cellular":{"password":""}}` to clear it. In the Network form replace the complete masked value to change the password or delete it to clear it. A masked response cannot confirm the exact secret.

## Verification scope

Host checks passed with GCC, AddressSanitizer and UndefinedBehaviorSanitizer using substitute Zephyr APIs, json-c and memory-backed persistence. These exercised the application descriptors, manager, shell callbacks and extracted HTTP GET/PUT handlers. The cellular checks covered legacy restore, unchanged writes, rollback, priority conflicts, invalid APNs, authentication options, password masking and clearing, maximum lengths, split requests and overflow. Leak detection was unavailable. No native Zephyr build, target NVS write, physical route transition or USB stress test was performed.

Run `node tests/network_config/form_test.cjs` from the application root for form and partial update tests using simulated DOM and HTTP. The optional Python Playwright test in the same folder requires Chromium and remains unverified. On hardware, build the application in the existing patched workspace, verify shell and HTTP read-back after reset, check stack headroom and confirm existing MQTT and TCP records remain unchanged.


## Integration checkpoint · 14 December 2026

Verify the effective NVS profile before enabling the modem. The examples above use test data. A changed profile may interrupt a live data session.
