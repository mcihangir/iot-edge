# 26. Automatic full firmware update and trial boot

NUCLEO-H563ZI · MCUboot swap using offset · full RSA-2048 signed images

Use this on a controlled development network. Every publisher on the command topic
can initiate outbound connections, erase the secondary slot or request a reset.
The project development key is public. Plain HTTP and FTP expose data in transit.
Keep credentials and sensitive URLs off the broker. Use a private broker with access
control, authenticated transport, a protected signing key and a deployment-specific
version policy before field use.

![Full update states](assets/update/flow.svg)

[Editable diagram](assets/update/flow.dot) · [Commands](24_command_manager.md) · [DFU controls](23_dfu_manager.md)

## Apply and build

This overlay targets the previous HTTP/FTP release with src/board_demo.c.
Extract it into the application root, preserving paths. Do not also apply patches.
For Git users the patches are mutually exclusive alternatives under patches/application.
Use automatic_update.patch on that HTTP/FTP release, firmware_update.patch on the earlier
flat Command Manager release, or command_manager.patch on clean c580fbd. The dependency
patches are unchanged. VERSION now identifies 0.4.0.

~~~powershell
python patches/dependency_patches.py verify ../..
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
python tools/check_mcuboot.py build/primary
~~~

Check the map, free RAM, update stack watermark and flash geometry on the target.
For the initial 0.3.0 to 0.4.0 migration, use the existing download command with
the 0.4.0 file. The old downloader still reports ready. Check TEST, issue
`{"id":15,"cmd":"system.reboot"}`, check the new version and run local
`dfu confirm` once after validating startup. The old build does not create an
automatic trial ticket. Alternatively install 0.4.0 using the normal development
procedure. Check for confirmed 0.4.0 and NONE before the automatic test.

For the first automatic trial change PATCHLEVEL in VERSION from 0 to 1 and
rebuild with the same board layout and signing key. Keep 0.4.0 running while
serving 0.4.1. Check the signed image version, including any signing overrides. Publish
only the unpadded application image from build/primary/iot-edge/zephyr/zephyr.signed.bin.
Do not publish a merged HEX, ELF, unsigned BIN, MCUboot image or private key.

## Serve the file and issue one command

For a lab HTTP server, use a new empty directory. This example assumes a PC reachable
from the board. Stop the server with Ctrl+C after testing.

~~~powershell
$dir = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
Copy-Item .\build\primary\iot-edge\zephyr\zephyr.signed.bin $dir.FullName
python -m http.server 8080 --directory $dir.FullName
~~~

Use a host reachable from the STM32. A phone-connected board on another network
cannot directly use a home PC's private LAN address. A public IP reading alone
does not establish inbound reachability. Test the file URL from the board's network.
For FTP use an anonymous read-only server with binary mode, SIZE, PASV and RETR.
Allow its passive data ports. PASV uses the control peer address and a port >=1024.

Subscribe to iot-edge/h563zi-test-8f31/response. Publish one compact request to
iot-edge/h563zi-test-8f31/command with QoS 0 and retain off. Use the actual topic
from NVS if different. Replace example.com with the file host. Choose either protocol.

~~~json
{"id":14,"cmd":"firmware.update","params":{"type":"full","url":"http://example.com:8080/zephyr.signed.bin"}}
~~~

~~~json
{"id":15,"cmd":"firmware.update","params":{"type":"full","url":"ftp://example.com/zephyr.signed.bin"}}
~~~

The URL determines the client. No extra subscription, enable setting, shell command
or persistent record is needed. Existing HTTP and FTP configuration profiles are
independent. No saved password is forwarded to a URL. The id is a correlation
number. Use a fresh one to distinguish later replies. The complete frame is at
most 255 bytes and the URL field allows up to 191 printable ASCII bytes.
IPv4 or DNS, lowercase schemes, an optional numeric port and a path are supported.
No userinfo, whitespace, fragments, redirects, compressed or chunked bodies,
FTP queries, TLS, delta reconstruction, MQTT chunks or raw TCP streams.
HTTP requires 200 and one nonzero Content-Length. FTP requires SIZE and a final
226 or 250. A plain URL without type is unsupported. source slot1 remains the
separate trusted manual staging path. Never use it to recover a failed transfer.

## Responses and recovery

~~~json
{"id":14,"cmd":"firmware.update","result":0,"status":"accepted"}
{"id":14,"cmd":"firmware.update","status":"downloading","progress":50,"result":0,"http":200}
{"id":14,"cmd":"firmware.update","status":"rebooting","progress":100,"result":0,"http":200}
{"id":14,"cmd":"firmware.update","status":"confirmed","result":0}
~~~

Each line is a separate message. A missing file ends with a failure such as

~~~json
{"id":14,"cmd":"firmware.update","status":"failed","progress":0,"result":-2,"http":404}
~~~

FTP snapshots use ftp in place of http. The code is the last protocol response
or zero before a response. The result is a negative platform errno on failure.
A 200 can coexist with a flash or image error. The command worker queues accepted
before releasing the update worker. Queue failure cancels the reservation.
This is local queue acceptance. QoS 0 delivery is best effort.

| State or condition | Behavior |
|---|---|
| connecting | Pin the current route, resolve IPv4 and open a nonblocking socket. |
| downloading | Report ten percent milestones, reset progress on retry. |
| retry | Release sockets, flash handle and route. Restart at byte zero after 5 s then 15 s. |
| verifying | Recompute SHA-256 from the withheld header and flash. Check TLVs. |
| rebooting | TEST read back. Allow 2 s for MQTT, then recheck TEST and reset automatically. |
| confirmed | Matching image confirmed and NONE observed. |
| rolled_back | Prior image running after a recorded trial. |
| not_applied | Pending target absent without an observed trial, for example after boot rejection or interruption. |
| failed | Release DFU. Inspect dfu status after any error while writing TEST metadata. |
| Concurrent update or reset | Busy while the guard is held. A pending trial also blocks staging. |
| MQTT disconnect | Continue if the transfer route survives. Coalesce snapshots and replay the latest on the same host, port, user, client and topic after SUBACK. |
| Reset or power loss | RAM status is lost. No automatic resume. A partial download has no TEST request. Inspect the actual boot state after interruption during metadata changes. |

Three total attempts. Retry network loss, DNS errors, refusal, timeout, premature
EOF, HTTP 408/429/5xx and FTP 4xx. Stop on bad format, 403/404, FTP 5xx, size,
flash or image errors. Each connect has 10 s and each receive inactivity interval
has 15 s. One 300 s deadline spans all attempts. Socket polling uses slices of up
to 500 ms. DNS resolution and synchronous flash and boot operations must return
before the worker can recheck its deadline. This is a cooperative time limit.

## Isolation and storage

The existing command thread validates JSON. One 4096-byte priority 9 update worker
calls download_run. HTTP and FTP use the same 1024-byte receive buffer and callback
interface. They own no thread or flash state. The route is acquired once per attempt.
The MQTT owner sends replies from a two-entry queue plus a latest-state mailbox.
Short phases may be skipped. The total RAM increase includes the stack, buffers,
mailbox, route identity, kernel objects and library overhead. Measure on the board.

The private DFU guard spans acceptance through terminal notification. The image writer never addresses Slot 0 or NVS. Settings stores a small transaction separately. The writer requires a confirmed primary, NONE, a
960 KiB secondary and an 8192-byte image offset. It reserves the last three
8 KiB sectors, leaving 950272 bytes for the signed file starting at 0x08102000.
It rejects wrong magic, header size other than 0x400, nonzero image flags and
impossible lengths. On a plausible header it invalidates the old image, clears
the trailer and scratch sector, then erases image sectors on demand. Each 256-byte
block is written in 16-byte units with readback. The first 16 bytes remain in RAM
until the complete file passes exact TLV length, SHA-256 and RSA-2048 TLV presence
checks. The hash covers header, payload and any protected TLVs. Signature
authentication occurs in MCUboot after reset. A damaged signature can still cause
a reboot and subsequent boot rejection.

## Automatic trial

Only URL downloads with type full use the automatic path. Before erasing the
first page, compare the MCUboot major, minor, revision and build number in order.
Equal returns -EALREADY and older returns -EPERM. This application check is
independent of any production bootloader anti-rollback counter. The trusted manual
source slot1 and dfu test paths stay manual.

After verifying the file, save and read back fota/pending in Settings/NVS.
It contains a format number, request id, route tag, target version, payload size
and a trial-seen flag. No user configuration was added. Failure to persist the
request prevents TEST. The worker holds DFU until reset. A local reply or
network delivery cannot hold up the 2 s grace period.

On the next boot the same update thread checks the record and primary version
and size against the running image. Automatic confirmation requires all of these

- A pending record, an unconfirmed primary and REVERT.
- Startup completed, configuration initialized and digital I/O initialization successful.
- At least 30 seconds of uptime and 10 seconds on one subscribed command session
  with fresh heartbeats (age at most 3 seconds). A reconnect restarts the interval.
- Matching broker, port, user, client id and command topic, compared using a
  non-secret 32-bit route tag. This correlation check provides no authentication.

The optional TCP peer, modem and HTTP dashboard are excluded. An unavailable
broker can cause rollback even for a working image. If health fails or uptime
reaches 120 seconds without meeting the checks, reset only if REVERT is still
pending. MCUboot then restores the previous image. A completely hung CPU needs
an external reset or an independent watchdog. The worker cannot recover a hard hang.
An unmarked trial stays manual. In the exceptional case of storage read failure
during an unconfirmed trial the supervisor requests rollback. A local operator
can still intervene through the trusted DFU console.

A successful confirmation is read back. A boot after power loss between confirmation
and record deletion recognizes the matching confirmed version. The result is moved
to RAM and the persistent entry removed. The next matching MQTT session receives
the outcome on the same response topic. Delivery is best effort. A further reset
before publishing can lose it. The previous firmware must also implement this
record format to report rollback. No additional thread or MQTT subscription is used.

See [trial and rollback](22_mcuboot_rollback.md).

## Verification scope

On Linux run python tests/update/run.py with GCC, Python cryptography and sanitizer
support. It serves a generated test image signed with an ephemeral RSA key and checks
the downloaded bytes against the source. To substitute a real application for success
cases set IOT_EDGE_SIGNED_BIN to its local path. The 28 transfer cases use real loopback TCP,
controlled HTTP and FTP peers, simulated network events, time, flash and boot state.
Twelve additional simulated boot cases exercise normal and late subscription,
session replacement, unavailable broker, I/O failure, wrong route, confirmation
write failure, mismatched target, rejected image, damaged record, manual trial
and interrupted post-confirmation cleanup. Run without the optional binary to
execute those fixture-specific cases. The host also checks SHA-256 for 129 input lengths against Python hashlib.
Run tests/command, tests/mqtt and tests/dfu separately for JSON, mailbox and guard behavior.

Target acceptance still requires a Zephyr build and hardware. Start with a 404,
then interrupt a download, verify no TEST and check GPIO while busy. Exercise each
protocol, a broker reconnect, confirmed and reverted trials and power loss before
header commit. Check the flash layout and recovery path before interrupting power.
