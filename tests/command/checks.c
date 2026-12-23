/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

#define LOG_MODULE_REGISTER(...)
#define LOG_INF(...) do { if (0) printf(__VA_ARGS__); } while (0)
#define LOG_DBG(...)
#define LOG_ERR(...)
#define LOG_WRN(...)
#define ARG_UNUSED(x) ((void)(x))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define K_FOREVER -1
#define K_NO_WAIT 0
#define K_THREAD_DEFINE(id, size, fn, ...) static __typeof__(&fn) id = fn
#define K_MUTEX_DEFINE(name) int name
#define K_SEM_DEFINE(name, ...) int name
#define DT_ALIAS(name) TEST_##name
enum { TEST_digital_out2 = 1, TEST_digital_out1, TEST_digital_in1 };
#define GPIO_DT_SPEC_GET(node, prop) { .pin = node, .port = &port_stub }
struct device { const char *name; };
static const struct device port_stub = {"GPIO"};
struct gpio_callback { int unused; };
#define gpio_init_callback(cb, fn, mask) ((void)(fn))
#define gpio_remove_callback(port, cb) ((void)(cb))
typedef int k_timeout_t;
static int64_t now;
#define K_MSEC(ms) ((int)(ms))
static int64_t k_uptime_get(void) { return now; }
#define k_thread_start(t) ((void)(t))
#define gpio_add_callback(port, cb) ((void)(cb), 0)
#define gpio_pin_interrupt_configure_dt(pin, mode) ((void)(pin), 0)
#define k_sem_give(sem) ((void)(sem), sem_count++)
#define GPIO_OUTPUT_INACTIVE 0
struct gpio_dt_spec { int pin; const struct device *port; };
struct mcuboot_img_header_v1 { int version; };
#define BIT(n) (1U << (n))
#include "codec.inc"
static jmp_buf done;
static int level, error, toggles, tests, resets, sem_count;
static int input_level, event_at = -1, stop_at;
static void signal_input(void);
static void k_mutex_lock(int *m, int wait) { assert(wait == K_FOREVER && !(*m)++); }
static void k_mutex_unlock(int *m) { assert((*m)-- == 1); }
static int k_sem_take(int *s, int wait)
{
    assert(s && wait > 0);
    if (event_at >= now && event_at < now + wait) {
        now = event_at;
        event_at = -1;
        signal_input();
    }
    if (sem_count) {
        sem_count--;
        return 0;
    }
    if (now + wait > stop_at) {
        longjmp(done, 1);
    }
    now += wait;
    return -EAGAIN;
}
static unsigned int configured[4];
#define GPIO_INPUT 1
static int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, int flags)
{
    assert(flags == (spec->pin == TEST_digital_in1 ? GPIO_INPUT : GPIO_OUTPUT_INACTIVE));
    assert(++configured[spec->pin] == 1);
    return 0;
}
#define gpio_is_ready_dt(x) true
static int gpio_pin_toggle_dt(const struct gpio_dt_spec *spec)
{
    if (spec->pin == TEST_digital_out2) {
        toggles++;
    } else {
        assert(spec->pin == TEST_digital_out1);
        level = !level;
    }
    return 0;
}
static int gpio_pin_set_dt(const struct gpio_dt_spec *pin, int value)
{
    assert(pin && pin->pin == TEST_digital_out1);
    if (!error) {
        level = value;
    }
    return error;
}
static int gpio_pin_get_dt(const struct gpio_dt_spec *spec)
{
    return spec->pin == TEST_digital_out1 ? level : input_level;
}
#include "peripherals/io.c"
#ifdef CONFIG_PWM
struct pwm_dt_spec { uint32_t period; };
#define PWM_DT_SPEC_GET(node) { .period = 1000000U }
static bool pwm_ready;
static uint32_t pulse;
static int count, pwm_error;
#define pwm_is_ready_dt(p) (pwm_ready)
static int pwm_set_pulse_dt(const struct pwm_dt_spec *p, uint32_t value)
{
    assert(value <= p->period);
    pulse = value;
    return pwm_error;
}
#include "peripherals/pwm.c"
#endif
#ifdef CONFIG_BOARD_PWM_RAMP
static void k_msleep(int ms)
{
    assert(ms == 3);
    int percent = count <= 100 ? count : 200 - count;
    assert(pulse == (uint32_t)percent * 10000U);
    if (++count == 201) {
        longjmp(done, 1);
    }
}
#endif
#include "board_demo.c"
static void signal_input(void)
{
    input_isr(NULL, &input_callback, 0);
}
static int trial_rc = -EPERM;
int dfu_manager_request_test(void) { tests++; return trial_rc; }
int dfu_manager_reboot(void) { resets++; return -EBUSY; }
#define K_MSGQ_DEFINE(name, size, depth, align) static char name[depth][size]
static unsigned int n;
#define k_msgq_put(q, p, t) (n == ARRAY_SIZE(*(q)) ? -ENOMSG : (memcpy((*(q))[n++], p, sizeof(*(p))), 0))
static int k_msgq_get(void *q, void *frame, int wait);
#define CONFIG_APP_DFU_MANAGER 1
#include "firmware_update.h"
static bool active;
static update_listener_t listener;
bool firmware_update_busy(void) { return active; }
int firmware_update_prepare(const char *url, uint32_t id, uint32_t session, update_listener_t cb)
{
    assert(id == 3 && session == 7 && !strcmp(url, "http://host/fw.bin"));
    if (active) { return -EBUSY; }
    listener = cb;
    return 0;
}
void firmware_update_start(bool queued) { active = queued; }
#include "command/command_manager.c"

static int k_msgq_get(void *q, void *frame, int wait)
{
    assert(wait == K_FOREVER);
    if (!n) {
        longjmp(done, 1);
    }
    size_t size = sizeof(command_queue[0]);
    memcpy(frame, q, size);
    memmove(q, (char *)q + size, --n * size);
    return 0;
}

static struct command_reply last;
static int replies;

static int capture(const struct command_reply *r)
{
    assert(r->session == 7);
    replies++;
    last = *r;
    return 0;
}

static void drain(void)
{
    if (!setjmp(done)) {
        command_tid(NULL, NULL, NULL);
    }
}

/* Feed two fragments through the application's actual MQTT receive step. */
struct mqtt_client { const char *wire; };
static uint8_t payload_buffer[256];
static size_t payload_left, payload_offset;
static int64_t payload_deadline = 100;
static bool command_candidate;
static uint32_t command_session = 7;
#define session_valid() true
#define queue_reply capture
static int mqtt_read_publish_payload(struct mqtt_client *c, uint8_t *dst, size_t remaining)
{
    size_t chunk = payload_offset ? remaining : 9;

    assert(chunk <= remaining);
    memcpy(dst, c->wire + payload_offset, chunk);
    return (int)chunk;
}
struct mqtt_utf8 { const uint8_t *utf8; size_t size; };
struct mqtt_publish_param {
    struct { struct { struct mqtt_utf8 topic; int qos; } topic; } message;
    int retain_flag, dup_flag;
};
enum { MQTT_QOS_0_AT_MOST_ONCE = 0 };
static bool subscribed = true;
#include "payload.inc"

/** @brief Run the production topic filter and two payload fragments before dispatch. */
static void receive_publication(const char *topic, const char *json, bool expect_command)
{
    struct mqtt_client client = { .wire = json };
    int before = replies;

    payload_offset = 0;
    payload_left = strlen(json);
    payload_deadline = now + 5000;
    struct mqtt_publish_param publish = {
        .message.topic.topic = { (const uint8_t *)topic, strlen(topic) },
    };
    command_candidate = accepts_command(&publish);
    assert(command_candidate == expect_command);
    assert(!payload_step(&client) && !n);
    assert(!payload_step(&client) && !payload_left);
    if (!expect_command) {
        assert(!n && replies == before);
        return;
    }
    assert(n == 1);
    memset(payload_buffer, 0, sizeof(payload_buffer));
    drain();
    assert(replies == before + 1 && strstr(last.json, "\"result\":0"));
}

static void receive_command(const char *json)
{
    receive_publication(command_topic, json, true);
}

static void check(const char *s, int result)
{
    int before = replies;
    char expected[40];

    assert(!command_manager_submit(s, strlen(s), 7, capture));
    drain();
    assert(replies == before + 1);
    snprintf(expected, sizeof(expected), "\"result\":%d", result);
    assert(strstr(last.json, expected));
    if (result) {
        assert(!last.after_send && strstr(last.json, "\"error\""));
    }
}

#define ON "{\"id\":1,\"cmd\":\"io.set\",\"params\":{\"channel\":1,\"value\":1}}"
#define REBOOT "{\"id\":2,\"cmd\":\"system.reboot\"}"
#define UPDATE "{\"id\":3,\"cmd\":\"firmware.update\",\"params\":"

int main(void)
{
    char data[COMMAND_MAX_BYTES + 1] = {0};
    assert(command_manager_submit(NULL, 1, 7, capture) == -EINVAL);
    assert(command_manager_submit(data, sizeof(data), 7, capture) == -EMSGSIZE);
    assert(command_manager_submit(REBOOT, sizeof(REBOOT), 7, capture) == -EINVAL);
    check(ON, -EAGAIN);
    assert(!io_init());
    assert(configured[TEST_digital_in1] && configured[TEST_digital_out1] && configured[TEST_digital_out2]);
    assert(io_toggle(0) == -EINVAL);
    board_demo_start();
#ifdef CONFIG_PWM
    assert(pwm_set_duty(1, 50) == -ENODEV);
    pwm_ready = true;
    assert(pwm_set_duty(0, 0) == -EINVAL);
    assert(pwm_set_duty(2, 0) == -EINVAL);
    assert(pwm_set_duty(1, 101) == -EINVAL);
    assert(!pwm_set_duty(1, 37) && pulse == 370000);
    pwm_error = -EIO;
    assert(pwm_set_duty(1, 100) == -EIO);
    pwm_error = 0;
    assert(!count);
#endif
#ifdef CONFIG_BOARD_PWM_RAMP
    if (!setjmp(done)) {
        pwm_ramp_tid(NULL, NULL, NULL);
    }
    assert(count == 201);
    puts("PASS 201 PWM samples, period, 3 ms step, duty limits and driver errors");
#endif
    assert(io_set(2, true) == -EINVAL);
    assert(io_set(UINT32_MAX, true) == -EINVAL);
    assert(io_get(NULL) == -EINVAL);
    uint32_t snapshot;
    input_level = 1;
    assert(!io_get(&snapshot) && snapshot == 1);
    input_level = 0;
    error = -EIO;
    check(ON, -EIO);
    assert(!level);
    error = 0;
    receive_publication(telemetry_topic, ON, false);
    assert(!level);
    receive_command(ON);
    assert(level);
    receive_command(ON);
    assert(level);
    puts("PASS identical io.set payload on telemetry ignored, command activates LD2, repeat ON stays ON");
    assert(level && !strcmp(last.json, "{\"id\":1,\"cmd\":\"io.set\",\"result\":0}"));
    /* B1 at 350 ms must not postpone the periodic edge at 1000 ms. */
    event_at = 350;
    stop_at = 1000;
    if (!setjmp(done)) {
        digital_demo_tid(NULL, NULL, NULL);
    }
    assert(toggles == 2 && now == 1000 && !level && !output_lock);
    puts("PASS B1 inverted the same output while LD3 kept its timing");
    signal_input();
    assert(!io_wait(K_MSEC(1)));
    assert(!io_toggle(IO_OUTPUT_1));
    check("{\"id\":1,\"cmd\":\"io.set\",\"params\":{\"channel\":1}}", -EINVAL);
    check("{\"id\":1,\"cmd\":\"io.set\",\"params\":{\"channel\":1,\"value\":2}}", -EINVAL);
    check("{\"id\":1,\"cmd\":\"io.set\",\"params\":{\"channel\":2,\"value\":0}}", -EINVAL);
    assert(level);
    receive_command("{\"id\":2,\"cmd\":\"io.set\",\"params\":{\"channel\":1,\"value\":0}}");
    assert(!level && toggles == 2);
    receive_command(ON);
    assert(level);
    uint32_t inputs;
    assert(!io_get(&inputs) && !inputs);
    check(" { \"params\" : {\"value\":0,\"channel\":1}, \"cmd\":\"io.set\",\"id\":4294967295 }\n", 0);
    assert(!level && strstr(last.json, "4294967295"));
    check("system.reboot", -EBADMSG);
    check(REBOOT "{}", -EBADMSG);
    check("{\"cmd\":\"system.reboot\"}", -EBADMSG);
    check("{\"id\":1,\"id\":2,\"cmd\":\"system.reboot\"}", -EBADMSG);
    check("{\"id\":4294967296,\"cmd\":\"system.reboot\"}", -EBADMSG);
    check("{\"id\":01,\"cmd\":\"system.reboot\"}", -EBADMSG);
    check("{\"id\":1,\"cmd\":\"system.reboot\",\"params\":{\"url\":\"x\"}}", -EINVAL);
    check("{\"id\":1,\"cmd\":\"system.reboot\",\"params\":{\"bad\":0}}", -EBADMSG);
    check("{\"id\":1,\"cmd\":\"other\"}", -ENOENT);
    check(UPDATE "{\"type\":\"delta\",\"url\":\"http://host/fw.bin\"}}", -ENOTSUP);
    check(UPDATE "{\"type\":\"full\",\"url\":\"http://host/fw.bin\"}}", 0);
    assert(active && strstr(last.json, "accepted"));
    check(REBOOT, -EBUSY);
    check(UPDATE "{\"type\":\"full\",\"url\":\"http://host/fw.bin\"}}", -EBUSY);
    listener(&(struct update_event){3, 7, "failed", 0, -ENOENT, 404, false});
    assert(last.snapshot && strstr(last.json, "\"http\":404"));
    active = false;
    check(UPDATE "{\"url\":\"https://example.com/app.bin\"}}", -ENOTSUP);
    check(UPDATE "{\"url\":\"x\",\"source\":\"slot1\"}}", -EINVAL);
    check(UPDATE "{}}", -EINVAL);
    assert(!tests && !resets);
    check(UPDATE "{\"source\":\"slot1\"}}", -EPERM);
    assert(tests == 1);
    trial_rc = 0;
    check(UPDATE "{\"source\":\"slot1\"}}", 0);
    assert(tests == 2 && !last.after_send && !resets);
    check(REBOOT, 0);
    assert(strstr(last.json, "accepted") && !resets && last.after_send() == -EBUSY);
    assert(resets == 1);
    strcpy(data, ON);
    assert(!command_manager_submit(data, strlen(data), 7, capture));
    memset(data, 0, sizeof(data));
    assert(!command_manager_submit(REBOOT, strlen(REBOOT), 7, capture));
    assert(command_manager_submit(ON, strlen(ON), 7, capture) == -ENOMSG);
    drain();
    assert(level && !n && resets == 1 && last.after_send);
    puts("PASS fragmented MQTT through JSON and io, dispatch, LD2 + B1, independent LD3, DFU, deferred reboot, queue copy and backpressure");
}
