# 10 — Web Management Interface

The Network page edits three enable flags, three priorities and the Wi-Fi and cellular profiles. MQTT and FTP have [credential controls](19_credentials.md). Password read-back confirms only whether a password is set. It sends nested partial updates and verifies them by reading the stored policy back. See [network configuration](14_network_config.md).


## Interface controls · 16 December 2026

Ethernet, Wi-Fi and Cellular each have an independent switch and priority. The switch shows configuration intent. The Dashboard reports runtime state. The Wi-Fi profile is stored only. The board currently routes traffic over Ethernet or cellular. Turning both off can disconnect this page even when Wi-Fi is enabled.

Inactive fields remain visible and disabled. The same behavior applies to Telemetry, TCP Client, TCP Server, UDP, MQTT Client, HTTP Client and FTP Client. Field validation and submission skip disabled groups. Toggling a group back on before applying recovers edits. Applying with the group off discards its pending edits on read-back and preserves stored settings, including passwords. Multiple priority changes can still use one PUT. Clear the Wi-Fi password when selecting Open. Replace a masked value to change a password or clear the field to remove it.

Run `node tests/network_config/form_test.cjs` for simulated DOM and HTTP checks. The optional `python tests/network_config/web_test.py` requires Playwright and Chromium. After rebuilding the firmware, refresh the browser cache and verify the cards, ordering and disabled states. Check `config show` after applying and rebooting.

## Earlier implementation notes

**Project:** IoT-Edge · Zephyr v4.3.0 · STM32 NUCLEO-H563ZI  
**Updated:** 2026-12-05  
**Status:** Dashboard and configuration UI implemented; latest build reported working.

## 1. Architecture

Three assets (`index.html`, `style.css`, `app.js`) are embedded as gzip resources by CMake and served by the Zephyr HTTP Server. Browser-side code calls relative `/api/v1/` endpoints; no external application framework or local filesystem is required. See [HTTP Server](05_http_server.md) for request processing and endpoint inventory.

## 2. Navigation

```text
OVERVIEW
  Dashboard
CONFIGURATION
  System
  Network
  Telemetry
SERVICES
  TCP Client
  TCP Server
  UDP
  MQTT Client
  HTTP Client
  FTP Client
HARDWARE
  I/O Control
MAINTENANCE
  Diagnostics
  Maintenance
```

Group headings are non-interactive. System, I/O Control and future maintenance functionality are reserved UI destinations, not proof of implemented APIs. Telemetry has one configuration page only. Desktop navigation uses a 240 px sidebar; narrow viewports use responsive groups.

## 3. Dashboard

- Four summary tiles: network, uptime, MCU temperature, IP address.
- System Information and GNSS Location, with the original OpenStreetMap iframe where coordinates are available. Map access requires browser Internet access; coordinates remain usable without map access. Simulated GNSS must not be mistaken for a real fix.
- Service Status: HTTP Server, TCP Client, TCP Server, UDP, MQTT Client, HTTP Client, FTP Client. Only reported values are shown; absent, Unknown, Not implemented or equivalent unsupported states appear as `—`. Enabled configuration is not proof of an active connection.
- Telemetry Status: GNSS, Sensors, I/O, System. Configuration-derived Enabled/Paused/Disabled reflects reporting settings, not delivery. Runtime state can take precedence if firmware later reports `telemetry_status.<group>.status` and `interval_ms`; this runtime contract is not implemented in the supplied HTTP patch.

The final CSS correction keeps all four top tiles on one row at viewport widths above 700 px, two columns at 381–700 px, one at 380 px or below. System/GNSS sections stack when their available width is insufficient. The telemetry tile grid has its own breakpoints.

## 4. Configuration forms

A central JS schema registry maps pages to URLs, fields, types, limits and unit conversion. Each page reads its current configuration from the MCU. Unsupported or absent fields are disabled rather than filled with invented defaults. The Apply action sends only changed supported fields in a partial PUT, then reads back the resource. Reload warns about unsaved changes. HTTP errors, invalid JSON and missing endpoints remain visible as UI state instead of breaking navigation.

Telemetry intervals are displayed in seconds and sent in milliseconds. Zero disables an individual group; the master enable switch pauses all groups while preserving their intervals. MQTT uses host, port, ID, topics, keepalive and reconnect delay, with no per-transport telemetry interval. UDP is named UDP, not UDP Client. HTTP Client configuration contains URL and timeout; FTP Client configuration contains connection settings, not a transfer operation.

## 5. Refresh and caching

Dashboard polls status and GNSS approximately every five seconds, after the preceding refresh finishes; system info is cached after a successful request. Telemetry config refresh is less frequent (10 s when supported, 30 s after unsupported/error responses). Fetch requests have a five-second timeout; navigation aborts outdated requests and the page ignores stale results. Dashboard refresh pauses when hidden and resumes on visibility change. The browser uses no-store requests for API data. Embedded asset changes still require regenerating the firmware and flashing it; verify served JS/CSS if stale content appears.

## 6. Testing and limitations

The final web package (`iot-edge-web-dashboard-fix.zip`) contains the three assets. Earlier Chromium tests used mocked API responses, not a physical MCU, and covered forms, missing endpoints and responsive layout. The user subsequently reported a successful build and operation. The latest serial log confirms HTTP status/GNSS/info responses, DHCP and MQTT telemetry; it does not independently demonstrate all seven live configuration writes. Verify all configuration forms against the device, including rollback of invalid values, unknown service states and simultaneous browser sessions. Authentication, TLS, secret management and production exposure remain unresolved.

## References

- [HTTP Server](05_http_server.md)
- [Configuration Manager](03_configuration_manager.md)
- [Telemetry Manager](06_telemetry_manager.md)
