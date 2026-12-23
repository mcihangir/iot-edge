# 24. MQTT JSON commands

NUCLEO-H563ZI · main c580fbd · Zephyr 4.5 · MCUboot 2.5

Use the existing MQTT client settings. There is no new terminal command, configuration
record or Kconfig option. The existing config, modem and dfu console groups stay intact.

**Public broker warning.** Anyone who can publish to the configured topic can change
the LED, trigger a download, schedule a staged image or reset the device. The default public broker is
for supervised tests only. Do not send credentials or private URLs.

## Quick test

Use a different client ID in MQTT Explorer. Wait for the board's SUBACK. Read the
actual subscription with the existing `config get mqtt_client subscribe_topic` if
NVS overrides the defaults. Subscribe to responses first. Publish one JSON object
per message, QoS 0, retain off. No quotes around the entire payload.

| Direction | Factory topic |
|---|---|
| Controller to board | `iot-edge/h563zi-test-8f31/command` |
| Board to controller | `iot-edge/h563zi-test-8f31/response` |
| Existing telemetry | `iot-edge/h563zi-test-8f31/telemetry` |

The adapter replaces the final command segment with response. For a custom
subscription like lab/device/in, it appends /response. Use a literal subscription
distinct from telemetry. Wildcard subscriptions do not execute commands.

### TestMQTT setup

In the left SUBSCRIBE panel add the response topic. In the right PUBLISH panel
replace the telemetry topic with the command topic. Receiving your own command
JSON on telemetry is a broker echo. A device response has the matching id, cmd
and result on the response topic. Subscribing to responses only affects visibility.

Turn LD2 off with B1 before sending ON. Repeating value 1 keeps LD2 on. Press B1
once to turn it off again, then publish ON followed by OFF. The reported io.state
is the input bitmap, not a readback of the yellow LED.

### Set and clear the yellow button LED

~~~json
{"id":1,"cmd":"io.set","params":{"channel":1,"value":1}}
~~~

~~~json
{"id":2,"cmd":"io.set","params":{"channel":1,"value":0}}
~~~

Channel 1 maps to DT_ALIAS(digital_out1), yellow LD2 on PF4. MQTT writes and B1
toggles use the same mutex. Each press inverts the current state. Red LD3 on
PG4 (alias digital-out2) keeps toggling every second. Green LD1 keeps its PWM behavior.
The io telemetry bitmap reports the button input, not the LED output.

Test ON, press B1 once to turn LD2 off, then once to turn it on. Send OFF.
Check the command_manager log and response after each MQTT write. Verify that
LD3 keeps blinking throughout.

### Trace a missing LED change

The only public Command Manager function is command_manager_submit(). After
dispatch, io.set calls io_set(channel, value). B1 calls io_toggle(1).
io.c owns the shared Devicetree output, initialization and locking.
No shell command or configuration option is needed.

1. Check for "JSON command worker ready (io)" and the Output 1 port and pin
   at boot. If absent, check which signed application image actually booted.
2. Press B1 once. Expect action=toggle and a logical readback of 0 or 1.
3. Send the opposite value after SUBACK. Check MQTT RX bytes and eligible=1.
   If absent, check the broker and exact topic. If eligible=0, check QoS, DUP,
   retain and the current subscription. No output is changed by a rejected frame.
4. Check format/decode warnings and the command id and result. The io line
   reports the driver's return code and logical readback. A negative readback
   reports a read error. A successful write alone cannot prove light output.
   Compare B1 and MQTT readback using the same physical LED.

Example reply

~~~json
{"id":1,"cmd":"io.set","result":0}
~~~

### Schedule a trial of a completed image

~~~json
{"id":3,"cmd":"firmware.update","params":{"source":"slot1"}}
~~~

Use [the staging guide](22_mcuboot_rollback.md) and [DFU checks](23_dfu_manager.md)
first. Verify the full signed BIN independently, including offset and clean trailer.
Stop all flash writes before issuing commands. The manager only requests TEST.
A zero result means TEST readback succeeded. It does not verify the entire package,
restart the board or confirm the trial. Check dfu status before a separate reset.
On failure, inspect state before retrying. Never overwrite the rollback image.

### Download a full signed image

~~~json
{"id":14,"cmd":"firmware.update","params":{"type":"full","url":"http://example.com:8080/zephyr.signed.bin"}}
~~~

See [full firmware downloads](26_firmware_update.md) for FTP, status, limits and
test procedures. The first reply acknowledges queueing. Full updates reboot automatically and report a subsequent boot outcome using the same id.
Only the most recent update snapshot can cross a reconnect to the same route.

### Restart

~~~json
{"id":5,"cmd":"system.reboot"}
~~~

~~~json
{"id":5,"cmd":"system.reboot","result":0,"status":"accepted"}
~~~

The existing DFU reboot function runs only after the MQTT library accepts the local
publish and the session still passes validation. QoS 0 does not guarantee delivery.
A busy DFU guard may still prevent reset. Check the UART log and running version.
An unconfirmed trial may revert. Local trials require dfu confirm. Managed trials run the automatic health supervisor.

## Message contract

Each object requires an unsigned 32-bit id and a case-sensitive cmd up to 31 bytes.
The id correlates requests and replies. It does not suppress duplicates. Omit params
or use {} for reboot. io.set requires both numeric fields. firmware.update needs
either source alone or type and url together. The wire format is a restricted JSON subset of 1–255 bytes.
Use printable ASCII strings without escape sequences, unsigned decimal integers,
and standard JSON whitespace. Duplicate or unknown keys, overflow, extra objects
and missing required fields are rejected. An embedded NUL or empty payload is dropped.

~~~json
{"id":6,"cmd":"io.set","result":-22,"error":"Invalid parameters"}
~~~

Zero reports success or acceptance as described above. Failures carry negative errno
and a short error. Malformed envelopes use id 0, empty cmd and -EBADMSG. Unknown
commands use -ENOENT. Unsupported downloads use -ENOTSUP. Payloads of 256 bytes
or more retain the MQTT client's existing oversize session error behavior.

## Execution and extension

![Request and response ownership](assets/command_manager/flow.svg)

[Editable diagram](assets/command_manager/flow.dot)

The MQTT callback records topic eligibility before the event expires. It ignores
pre-SUBACK, retained-flagged, DUP-flagged and non-QoS-0 deliveries. A broker may
clear the retain flag on live forwarding. A completed frame enters a two-entry
k_msgq with K_NO_WAIT. A single worker (3072-byte requested stack, priority 8)
checks structure and presence, uses the existing json_decode API with command
descriptors and calls a static handler. No application heap allocation is needed.

The reply callback copies a result to a second two-entry queue. Only the MQTT
worker publishes. Old session replies and deferred resets are discarded. Accepted
GPIO and trial requests may still execute after disconnect. Full queues drop the
new item and log the failure. A missing response does not prove a failed operation.
Check device state before retrying. Telemetry still uses its original Zbus channel.

To extend, add typed fields and presence flags in src/command/command_manager.c,
validate the exact parameter set in the handler and register the name in commands[].
Never retain pointers into a frame. Delegate slow transfers to their own service.
The current build includes this worker with APP_MQTT_CLIENT. Its API has no MQTT
types. Another transport can supply its own sink and session token later.

## Build and validation

Merge the overlay directly into the original application root. Skip earlier ZIPs.
After copying, follow [the board build guide](25_peripherals.md). The application patch is an alternative to copying files. Do not apply both.
Keep the existing signing key, NVS partition and patched dependencies.

~~~cmd
python patches/dependency_patches.py verify ../..
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
python tools/check_mcuboot.py build/primary
~~~

On Linux run python3 tests/command/run.py, python3 tests/mqtt/run.py and
python3 tests/dfu/run.py with GCC and libjson-c. The host uses kernel, driver,
MQTT and JSON adapters. Check real Zephyr decoding, RAM, stack high-water marks,
normal telemetry, retained replay, reconnects, trial, confirmation and rollback
on the board. Hardware and live broker acceptance are pending.
