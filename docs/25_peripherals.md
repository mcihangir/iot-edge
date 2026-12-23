# 25. Digital I/O and PWM

The peripheral modules expose logical signals. The board example defines what
happens when a button is pressed and when an output changes. No new application
shell command, MQTT setting, persistent field or dependency patch is required.

![Signal routing](assets/peripherals/routing.svg)

[Editable graph](assets/peripherals/routing.dot) · [MQTT examples](24_command_manager.md)

## Names and responsibilities

| Module | Owns | Callers |
|---|---|---|
| src/peripherals/io.c | GPIO setup, one input interrupt, binary semaphore, output mapping and mutex | Main, telemetry, commands, board example |
| src/peripherals/pwm.c | PWM channel lookup, bounds and conversion to pulse width | Board example or a future controller |
| src/board_demo.c | B1 toggle, heartbeat deadline and optional triangular PWM ramp | Main |

The io_ and pwm_ prefixes match the module names. Use io_get for the input
bitmap, io_set for an absolute output, io_toggle for a relative change and
io_wait for a timed wait on input 1. The public PWM API uses pwm_set_duty.
The board example owns the timing. Both peripheral modules are threadless.

| Signal | Devicetree alias | Existing board wiring | Behavior |
|---|---|---|---|
| Digital input 1 | digital-in1 | PC13, B1 | Active edge for local toggle, bit 0 for telemetry |
| Digital output 1 | digital-out1 | PF4, yellow LD2 | MQTT absolute value and B1 toggle share one mutex |
| Digital output 2 | digital-out2 | PG4, red LD3 | Initial toggle, then one toggle per second |
| PWM output 1 | pwm-out1 | PB0, TIM3 CH3, green LD1 | Existing 1 ms period, 0–100–0% sweep |

## Calling the APIs

Call io_init once before starting consumers. main logs partial failures
and starts the remaining services. An unavailable channel does not disable a
healthy one. The interrupt only releases a binary semaphore. Close edges can
coalesce. The level bitmap remains readable if interrupt setup alone fails.

~~~c
#include "io.h"
#include "pwm.h"

uint32_t inputs;
int rc = io_get(&inputs);
if (rc == 0 && (inputs & 1U)) {
    rc = io_set(IO_OUTPUT_1, true);
}
~~~

Use io_toggle(IO_OUTPUT_1) for a relative change. Output 2
is reserved for local toggling. io.set cannot claim it. Channel IDs start at 1.
The command handler validates numeric 0 or 1. The peripheral validates the
channel. The readback log is a diagnostic. The driver return code determines
the result. Telemetry continues to describe the button input.

With CONFIG_PWM=y, pwm_set_duty(1, 37) requests 37 percent at the period
specified in the overlay. Invalid channels and duty above 100 return -EINVAL.
Disable CONFIG_BOARD_PWM_RAMP before giving another controller ownership of
PWM output 1. The example would otherwise overwrite a one-off write within
about 3 ms. The previous CONFIG_APP_PWM_LED setting has been replaced. Update
any external configuration fragments too.

## Execution model

| Thread | Priority | Requested stack | Wait |
|---|---:|---:|---|
| digital_demo_tid | 4 | 1024 B | io_wait until the next heartbeat edge |
| pwm_ramp_tid | 5 | 1024 B | 3 ms after each successful write |

Both start explicitly through board_demo_start after io_init. The
digital worker uses absolute uptime deadlines. Button activity does not restart
the timer. If delayed, it skips missed periods without rapidly replaying them.
The PWM worker exits on driver failure. The old UART demonstration only woke
another thread once per second. Console, UART shell and modem code are unchanged.
Four former 1024-byte stacks become two with the ramp enabled. This saves
2048 requested stack bytes relative to the previous JSON overlay. Actual RAM
and high-water marks require a target build. Command Manager has its own worker.

## Install from the existing Windows project

The board example is compiled directly from src/board_demo.c. Keep its
public header in include/board_demo.h. Run from the application root in
the activated workspace.

~~~cmd
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
python tools\check_mcuboot.py build/primary
~~~

## Checks

Run python3 tests/command/run.py on Linux with GCC and libjson-c. It exercises
the same source with PWM absent, with the driver only and with the ramp enabled.
The host uses kernel, GPIO, PWM, MQTT and codec adapters. It checks one-time
configuration, input sampling, B1 at 350 ms, the periodic edge at 1000 ms,
fragmented MQTT ON/OFF, denied output 2, duty bounds and 201 ramp samples.

On target verify the generated zephyr.dts aliases and PWM period. Check RAM,
stack usage and boot. Press B1 between two io.set writes. Confirm the yellow
output changes in both directions, red keeps blinking and green keeps fading.
Check the UART console, telemetry and response topic after reconnect. Pristine
Sysbuild, physical timing and board behavior still require target validation.
