# Wi-Fi profiles and service credentials

The update adds six optional fields to version 1. Copy the contents of the archive's `iot-edge` folder over the existing application. Keep the workspace, dependency patches and Settings partition. No new dependency patch or factory reset is required.

| Field | Default | Stored value |
| --- | --- | --- |
| `network.wifi.ssid` | Empty | Up to 32 bytes |
| `network.wifi.password` | Empty | Up to 63 bytes |
| `network.wifi.security` | `wpa2_psk` | `open`, `wpa2_psk`, `wpa3_sae` |
| `mqtt_client.username` | Empty | Up to 63 bytes |
| `mqtt_client.password` | Empty | Up to 63 bytes, requires a username when set |
| `ftp_client.password` | Empty | Up to 63 bytes, existing username defaults to anonymous |

The limits count bytes excluding the terminator. ASCII controls and DEL are rejected. Escaping can reduce the usable size with the Zephyr decoder. Keep real credentials out of source control. The Wi-Fi and FTP forms store settings only. Ethernet and cellular remain the live interfaces.

## Update a profile

Use the Network page or PUT the following nested body to `/api/v1/config/network`. All examples use disposable test data.

```json
{"wifi":{"ssid":"Lab network","security":"wpa2_psk","password":"demo-only"}}
```

A nonempty WPA2 passphrase must contain 8–63 bytes. The stored SAE profile accepts 1–63 bytes when set. Empty credentials and SSID are allowed for staged edits and older records, even if the old policy enabled Wi-Fi. An enabled flag does not certify a usable profile. Switching to an open network requires clearing the password in the same request or beforehand.

```json
{"wifi":{"security":"open","password":""}}
```

The MQTT worker rebuilds the CONNECT parameters from its own configuration snapshot on each attempt. Both fields empty select anonymous access. A username alone omits the password. A password alone is rejected. Set the username first in Shell and clear the password first when reverting. Prefer a single PUT to `/api/v1/config/mqtt-client` to change the broker and credentials together. Omitted credentials are preserved even when the host changes. Never send real credentials to the default public broker.

```json
{"host":"broker.lab.example","username":"demo","password":"test-only"}
```

For anonymous access send `{"username":"","password":""}`. Use `/api/v1/config/ftp-client` for FTP settings. FTP transfers are outside this release.

## Shell and persistence

```sh
config set network wifi.ssid "Lab network"
config set network wifi.security wpa2_psk
config set network wifi.password demo-only
config get network wifi.password
config get mqtt_client username
config get ftp_client password
config show
```

All fixed strings named `password` use the same descriptor traversal, including cellular. Public JSON and field reads return eight asterisks when set or an empty string when unset. JSON PUT accepts the mask to preserve a password. Use an empty string to clear one. Shell rejects the literal mask. Shell update acknowledgements omit submitted values. Shell input may still be echoed or retained in history. The Web form verifies the presence of a password, never the exact value.

The typed C API and Settings records contain unmasked data. HTTP and MQTT transports are unencrypted. Use isolated test networks. Keep the credentials out of logs and screenshots.

Existing service records overlay the embedded defaults in RAM. Missing keys inherit defaults. No automatic rewrite occurs on boot. Changed records are validated and checked for a JSON round trip before saving. Save errors leave the active configuration unchanged. The service keys, event IDs and schema version are unchanged.

Network HTTP bodies must be below 1024 bytes. MQTT and FTP retain 4096 and 3072 byte buffers. Shell service reads use 1024 bytes. Use individual field reads for larger escaped output. The storage buffer is 3072 bytes. Public JSON encoding reuses the mutex-protected verification buffer. Shell show reuses the same stack space across services.

## Verification

Run the following from the application root on Linux with Python 3, GCC, ASan, UBSan, libjson-c and Node.js.

```sh
python3 tests/config/run.py
python3 tests/mqtt/run.py
python3 tests/managers/run.py
node tests/network_config/form_test.cjs
```

The configuration test compiles the application manager, configuration descriptors, Shell callbacks and HTTP GET/PUT handlers. It substitutes single-threaded kernel calls, a json-c adapter and memory-backed storage. It exercises older records, rejected updates, split PUTs, oversized bodies, field limits, unchanged masked submissions, clearing and save rollback. MQTT checks use simulated library callbacks and local socket pairs. Manager tests simulate hardware. The form test uses a mock DOM and HTTP service. An additional browser test requires Python Playwright and Chromium.

```sh
python3 tests/network_config/web_test.py
```

### Board acceptance

1. Use the existing patched workspace. Run `python patches/dependency_patches.py verify ../..` and `west build -p always -b nucleo_h563zi -d build .`.
2. After a non-erasing update, check the original APN, Ethernet priority, MQTT host and TCP endpoint. Verify that Wi-Fi security defaults to wpa2_psk and previous policies survive.
3. Test two separate Wi-Fi and cellular passwords. Change only the SSID, reboot and verify both masked fields. Clear just one and check the other. Confirm plain text is absent from GET and Shell responses.
4. On a private test broker verify authenticated CONNECT, SUBACK and telemetry. Check rejection with an incorrect password and recovery after correction. Clear both fields and verify anonymous access on a broker configured to allow it.
5. Check stack headroom, free RAM, USB reconnection and Ethernet failover during configuration requests. Host checks cannot establish target timing, flash persistence or broker interoperability.
