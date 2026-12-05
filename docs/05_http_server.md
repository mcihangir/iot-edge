# 05 — HTTP Server and Web Dashboard

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-04  
**Status:** Embedded web UI, dynamic REST resources and TCP Client configuration tested on target.

## 1. Purpose and architecture

The device hosts its own web interface on TCP port 80 using Zephyr's native HTTP Server. A browser loads embedded HTML, CSS and JavaScript and requests live data through REST endpoints. No external application server is required for the dashboard itself.

![HTTP architecture](assets/http_server/architecture.svg)

## 2. Source organization

```text
include/http_server.h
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

| Method | Endpoint | Current behavior |
|---|---|---|
| GET | `/api/v1/status` | Network, uptime, temperature, IP, service states |
| GET | `/api/v1/system/info` | Device and firmware information |
| GET | `/api/v1/gnss` | Simulated GNSS position |
| GET | `/api/v1/config/tcp-client` | Runtime configuration JSON |
| PUT | `/api/v1/config/tcp-client` | Partial configuration update |
| GET/PUT | `/api/v1/config/tcp-server` | Not registered; GET verified 404 |

REST separates resources by URL and operations by HTTP method. This project uses PUT with partial-update semantics; that is an application convention rather than full resource replacement.

### 5.1 Status

Example from target testing:

```json
{
    "network": "READY",
    "uptime": 251,
    "temperature": 34.531,
    "ip_address": "10.134.104.96",
    "services": {
        "HTTP Server": "Running",
        "Network Manager": "READY",
        "Temperature Sensor": "Data available",
        "GNSS": "Simulation",
        "TCP Client": "Error",
        "TCP Server": "Not implemented",
        "MQTT Client": "Not implemented",
        "HTTP Client": "Not implemented",
        "FTP Client": "Not implemented"
    }
}
```

Uptime is seconds from `k_uptime_get()/1000`; temperature is Celsius, formatted from millidegrees without floating-point printf. Missing temperature is JSON null. Service states are readable strings; a packed 32-bit status code is planned, not implemented.

### 5.2 System information

Fields: `device_name`, `board`, `mcu`, `architecture`, `os`, `os_version`, `app_version`, `flash_kb`, `ram_kb`. This relatively static information is separate from telemetry.

### 5.3 GNSS

Fields: `latitude`, `longitude` (degrees), `altitude` (m), `speed` (m/s), `satellites`, `fix`, `simulated`. The handler converts fixed-point values to decimal JSON. GNSS is currently simulated. UTC, heading, DOP and accuracy estimates are future extensions.

## 6. Configuration GET and PUT

![Configuration request flow](assets/http_server/config_flow.svg)

The current TCP Client GET handler delegates serialization to `config_get_json("tcp_client", ...)`. PUT accumulates request fragments in a bounded writable buffer, adds a NUL terminator, and delegates parsing, validation and atomic commit to `config_set_json("tcp_client", ...)`. The buffer length is reset on completion or abort. HTTP no longer owns configuration descriptors or value validation.

```json
{"port": 5050}
```

| Result | HTTP status |
|---|---|
| Successful GET | 200 |
| Successful PUT | 204, no body |
| Invalid configuration (EINVAL/ERANGE) | 400 |
| Other manager failure | 500 |
| Missing resource | 404 |

Oversized body handling and simultaneous request isolation need further tests. Do not assume that a single static request buffer is safe for every multi-client scenario. Generic handler reuse must preserve request ownership and response lifetime.

## 7. Dashboard behavior

`app.js` uses Fetch API and JSON. Dashboard refreshes status and GNSS sequentially, approximately every five seconds after the previous refresh finishes. System information is cached in the page. Requests have a five-second timeout; navigation cancels old requests. Refresh pauses when the document is hidden and resumes on visibility change. Uptime is displayed as HH:MM:SS. Configuration forms read and write the corresponding REST resource.

The GNSS map uses an external OpenStreetMap iframe. The browser needs internet access for map tiles; local device data can still be displayed offline. The map is not hosted by the MCU.

## 8. Kconfig and resource usage

The following is the HTTP rollback/test profile discussed during development; verify the actual final `.config` before treating it as a release baseline.

```ini
CONFIG_APP_HTTP_SERVER=y
CONFIG_HTTP_SERVER_NUM_SERVICES=1
CONFIG_HTTP_SERVER_MAX_CLIENTS=4
CONFIG_HTTP_SERVER_CLIENT_BUFFER_SIZE=2048
CONFIG_HTTP_SERVER_MAX_STREAMS=10
CONFIG_HTTP_SERVER_STACK_SIZE=3072
CONFIG_HTTP_SERVER_MAX_URL_LENGTH=256
```

HTTP depends on application networking and selects the native server. Network contexts, connections, packet/buffer pools and poll descriptors also affect memory and concurrency. The application HTTP arrays in the inspected source total 6144 bytes: status 1024, system info 512, GNSS 512, configuration response 2048 and request 2048. This excludes native server buffers, stacks and networking pools. A reduced-resource build was observed at 105552 bytes linker RAM versus 148640 previously; the exact final profile after rollback was not measured in the available record. Avoid attributing the entire difference to HTTP.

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

Observed on 2026-12-04: 200, 204, 200, 400, 200, 404 respectively. Initial port 5003 became 5050; enabled remained false and all other fields were unchanged. UART `config show` also confirmed the earlier HTTP update to 5003. Boot logs showed successful HTTP startup, DHCP READY and periodic status/GNSS responses.

A transient dashboard failure (JavaScript not started, stale uptime and missing map) recovered without further firmware changes. Root cause was not established. Cache or interrupted requests are hypotheses, not confirmed causes. For recurrence, use DevTools Console and Network (Disable cache while DevTools is open), inspect failed requests and response headers before changing firmware. Raw status uptime of 251 seconds was correct during diagnosis.

## 10. Next steps and limitations

- Introduce a common configuration handler for TCP Client, TCP Server and future Telemetry/MQTT groups; verify `user_data`, request isolation and buffer lifetime before sharing buffers.
- Share dynamic data sources with the future Telemetry Manager, but keep dashboard refresh independent of telemetry transmission interval. System information remains separate.
- Add runtime-off compilation guards, multi-client and fragmented/aborted PUT tests, stack measurement and resource profiling.
- HTTP is a development interface without demonstrated authentication or TLS. Do not expose it to untrusted networks or return future MQTT passwords in plain JSON without a security design.

## References

- [Zephyr HTTP Server](https://docs.zephyrproject.org/latest/connectivity/networking/api/http_server.html)
- [Zephyr v4.3.0 HTTP service header](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/include/zephyr/net/http/service.h)
- [Configuration Manager](03_configuration_manager.md)
