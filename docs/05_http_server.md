# 05 — HTTP Server and Web Dashboard

See [Network GET and PUT examples](14_network_config.md).


**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-06  
**Status:** Embedded web UI and eight generic configuration endpoints; shared-model refactoring requires target regression testing.

## 1. Purpose and architecture

The device hosts its own web interface on TCP port 80 using Zephyr's native HTTP Server. A browser loads embedded HTML, CSS and JavaScript and requests live data through REST endpoints. No external application server is required for the dashboard itself.

![HTTP architecture](assets/http_server/architecture.svg)

## 2. Source organization

```text
include/http_server.h
include/data_types.h
include/json_schema.h
src/services/http/http_server.c
web/index.html
web/style.css
web/app.js
CMakeLists.txt
Kconfig
prj.conf
sections-rom.ld
```

`app_http_server_init()` invokes `http_server_start()` after configuration initialization and network manager startup. DHCP can finish later. The target test obtained `10.134.104.96` on Ethernet; this address is not fixed.

## 3. Embedded static resources

![Web build flow](assets/http_server/web_build.svg)

CMake generates gzip-compressed include files from the three web assets. Constant byte arrays embed them in firmware; no filesystem is required. The generated include directory is added to the application include paths. The linker section for `http_resource_desc_iot_http_service` registers resources with the service; `sections-rom.ld` participates in the application build.

```c
static const uint8_t app_js_gz[] = {
#include "app.js.gz.inc"
};
```

Static resource descriptors use `HTTP_RESOURCE_TYPE_STATIC`, `BIT(HTTP_GET)`, `content_encoding = "gzip"`, the appropriate MIME type, a data pointer and byte length. The browser decompresses the content.

| URL | Content type |
|---|---|
| `/` | text/html |
| `/style.css` | text/css |
| `/app.js` | application/javascript |

## 4. Service and resource registration

```c
HTTP_SERVICE_DEFINE(iot_http_service,
                    NULL,
                    &http_port,
                    CONFIG_HTTP_SERVER_MAX_CLIENTS,
                    HTTP_SERVER_BACKLOG,
                    NULL,
                    NULL,
                    NULL);
HTTP_RESOURCE_DEFINE(status_resource, iot_http_service,
                     "/api/v1/status", &status_detail);
```

The service macro defines the listening service, host binding (NULL for default binding), port pointer, concurrent client limit, listen backlog (10 here), and optional service parameters (unused here). The resource macro associates a URL and descriptor with the service. Dynamic descriptors use `HTTP_RESOURCE_TYPE_DYNAMIC`, a method bitmask, content type, callback and optional `user_data`.

```c
static int status_handler(struct http_client_ctx *client, enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx, void *user_data);
```

`client` identifies the connection and method; `status` describes request progress; `request_ctx` carries incoming data; `response_ctx` carries outgoing body, length, status and final-chunk flag; `user_data` is resource-specific callback context. GET handlers generate a response on `HTTP_SERVER_DATA_FINAL`. PUT handlers accumulate fragments and handle `HTTP_SERVER_DATA_ABORTED`.

## 5. REST API inventory

| Method | Endpoint | Purpose |
|---|---|---|
| GET | `/api/v1/status` | Network, uptime, temperature, IP and reported states |
| GET | `/api/v1/system/info` | Hardware/firmware identity |
| GET | `/api/v1/gnss` | Simulated GNSS data |
| GET/PUT | `/api/v1/config/network` | Network policy, stored Wi-Fi and cellular profiles with masked passwords |
| GET/PUT | `/api/v1/config/telemetry` | Telemetry configuration |
| GET/PUT | `/api/v1/config/tcp-client` | TCP Client configuration |
| GET/PUT | `/api/v1/config/tcp-server` | TCP Server configuration |
| GET/PUT | `/api/v1/config/udp` | UDP configuration |
| GET/PUT | `/api/v1/config/mqtt-client` | MQTT configuration |
| GET/PUT | `/api/v1/config/http-client` | HTTP Client configuration |
| GET/PUT | `/api/v1/config/ftp-client` | FTP Client configuration |

System and I/O Control configuration endpoints are not registered in the supplied HTTP patch. A configured service is not necessarily implemented.

### 5.1 Status

Example payload (illustrative, not a recorded response):

```json
{"network":"READY","uptime":251,"temperature_mc":34531,"temperature_valid":true,"ip_address":"10.134.104.96","services":{"HTTP Server":"Running","TCP Client":"Idle","MQTT Client":"Unknown"}}
```

Uptime is seconds; temperature is millidegrees Celsius. `temperature_valid` indicates whether the value may be displayed. `schema_status` defines the serialized members, not the initializer alone. The current nested `services_status` descriptor includes the legacy provider status keys (Network Manager, Temperature Sensor, GNSS) and UDP. `status_handler()` builds a `device_status` snapshot using the shared models. The browser accepts absent states and displays only the seven communication services. MQTT state in this HTTP patch is `Unknown` despite successful MQTT publishing; no live MQTT state accessor is wired here.

### 5.2 System information

Fields: `device_name`, `board`, `mcu`, `architecture`, `os`, `os_version`, `app_version`, `flash_kb`, `ram_kb`.

### 5.3 GNSS

Uses `schema_gnss`: `type`, `latitude_e6`, `longitude_e6`, `altitude_mm`, `speed_mm_s`, `satellites`, `fix`, `simulated`. Coordinates are scaled integers. Browser converts to degrees/metres/km/h. GNSS remains simulated. The handler initializes `struct gnss_data data = { .type = "gnss" };`, calls `gnss_get_data(&data)` and encodes that same object. No separate JSON-only GNSS structure is created. `system_info_get()` continues to return a pointer to immutable system information. See [Central JSON Schema](08_json_schema.md).

## 6. Generic configuration GET and PUT

`HTTP_CONFIG_RESOURCE_DEFINE` registers each URL with a service name, its own context and a bounded buffer. All endpoints share `http_config_handler`, dispatching to `http_config_get_handler` or `http_config_put_handler`. GET delegates to `config_get_json`; PUT accumulates fragments and invokes `config_set_json` on the final chunk. An abort resets request state. PUT intentionally applies a partial update rather than full resource replacement.

| Endpoint group | Buffer bytes |
|---|---:|
| network | 1024 |
| telemetry | 512 |
| tcp-client | 2048 |
| tcp-server | 512 |
| udp | 2048 |
| mqtt-client | 4096 |
| http-client | 2048 |
| ftp-client | 3072 |

The [password rules](19_credentials.md) apply to network, mqtt-client and ftp-client. Per-resource arrays occupy 15360 bytes, excluding contexts and 2048 bytes of status/system/GNSS response arrays. Buffers are shared between GET and PUT within each resource; separate resources have separate buffers. Same-resource concurrency, response lifetime and abort isolation still require testing.

```mermaid
flowchart LR
  A[HTTP resource / user_data] --> B[Generic handler]
  B -->|GET| C[config_get_json]
  B -->|PUT fragments / final| D[config_set_json]
  C --> E[Central schema / RAM snapshot]
  D --> E
  E --> F[HTTP status / response]
```

| Result | HTTP status |
|---|---|
| Successful GET | 200 |
| Successful PUT | 204 |
| Invalid update (EINVAL, ERANGE, ENOSPC, E2BIG) | 400 |
| Unknown resource/service | 404 |
| Oversized request | 413 |
| Other manager failure | 500 |

## 7. Dashboard behavior

See [Web Management Interface](10_web_interface.md) for the navigation, refresh behavior, configuration forms and responsive layout. HTTP dashboard refresh is independent of telemetry reporting periods. Browser map access requires Internet connectivity.

## 8. Kconfig and resource usage

The following matches `prj.conf` in the last full archive; verify the generated `.config` of the current build.

```ini
CONFIG_APP_HTTP_SERVER=y
CONFIG_HTTP_SERVER_NUM_SERVICES=1
CONFIG_HTTP_SERVER_MAX_CLIENTS=4
CONFIG_HTTP_SERVER_CLIENT_BUFFER_SIZE=2048
CONFIG_HTTP_SERVER_MAX_STREAMS=10
CONFIG_HTTP_SERVER_STACK_SIZE=3072
CONFIG_HTTP_SERVER_MAX_URL_LENGTH=256
```

HTTP depends on application networking and selects the native server. Network contexts, connections, packet/buffer pools and poll descriptors also affect memory and concurrency. Before adding the network buffer, the HTTP patch allocated 16384 bytes for the seven configuration buffers and three dynamic status/info/GNSS response arrays, excluding contexts. This excludes native server buffers, stacks and networking pools. A reduced-resource build was observed at 105552 bytes linker RAM versus 148640 previously; the exact final profile after rollback was not measured in the available record. Avoid attributing the entire difference to HTTP.

## 9. Target testing and troubleshooting

![Test topology](assets/http_server/test_topology.svg)

The EVB connects to Android via USB Ethernet; PC Chrome Remote DevTools accesses the Android browser through wireless debugging. The PC need not have a direct route to the EVB. Run the following in the dashboard's remote Console (this modifies volatile test configuration):

```javascript
(async () => {
    const url = '/api/v1/config/tcp-client';
    async function test(name, path, data) {
        const response = await fetch(path, {
            method: data ? 'PUT' : 'GET',
            headers: {'Content-Type': 'application/json'},
            body: data ? JSON.stringify(data) : undefined,
            cache: 'no-store'
        });
        console.log(name, response.status, await response.text());
    }
    await test('01 - Current config', url);
    await test('02 - Partial update', url, {port: 5050});
    await test('03 - Verify update', url);
    await test('04 - Invalid update', url, {port: 70000, enabled: true});
    await test('05 - Verify rollback', url);
    await test('06 - TCP Server', '/api/v1/config/tcp-server');
})();
```

Historical two-service HTTP build, 2026-12-04: 200, 204, 200, 400, 200, 404 respectively. TCP Server is now registered; expect GET 200 in the new build. Initial port 5003 became 5050; enabled remained false and all other fields were unchanged. UART `config show` also confirmed the earlier HTTP update to 5003. Boot logs showed successful HTTP startup, DHCP READY and periodic status/GNSS responses.

A transient dashboard failure (JavaScript not started, stale uptime and missing map) recovered without further firmware changes. Root cause was not established. Cache or interrupted requests are hypotheses, not confirmed causes. For recurrence, use DevTools Console and Network (Disable cache while DevTools is open), inspect failed requests and response headers before changing firmware. Raw status uptime of 251 seconds was correct during diagnosis.

## 10. Next steps and limitations

- Test each of the eight GET/PUT endpoints, valid partial updates, invalid values, oversized and aborted requests, concurrent requests and response lifetime.
- Verify generated configuration and stack/RAM usage with the expanded buffers; test runtime-off build.
- Report actual transport states through stable accessors; never infer connection from `enabled`.
- HTTP is a development interface without demonstrated authentication or TLS. Do not expose it to untrusted networks.

## References

- [Zephyr HTTP Server](https://docs.zephyrproject.org/latest/connectivity/networking/api/http_server.html)
- [Zephyr v4.3.0 HTTP service header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/net/http/service.h)
- [Configuration Manager](03_configuration_manager.md)
