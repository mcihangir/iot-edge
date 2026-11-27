#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/printk.h>

#include "app_pwm.h"

#define PWM_LED_NODE       DT_ALIAS(pwm_led0)

#define PWM_THREAD_STACK   1024
#define PWM_THREAD_PRIO    5
#define PWM_UPDATE_MS      3//20

static const struct pwm_dt_spec pwm_led =
    PWM_DT_SPEC_GET(PWM_LED_NODE);

K_THREAD_STACK_DEFINE(pwm_stack, PWM_THREAD_STACK);

static struct k_thread pwm_thread;

static void pwm_thread_handler(void *p1,
                               void *p2,
                               void *p3)
{
    int duty = 0;
    int step = 1;
    int ret;
    uint32_t pulse;

    while (1) {
        pulse = (uint64_t)pwm_led.period * duty / 100;

        ret = pwm_set_pulse_dt(&pwm_led, pulse);

        if (ret < 0) {
            printk("PWM error: %d\n", ret);
            return;
        }

        if (duty == 100) {
            step = -1;
        } else if (duty == 0) {
            step = 1;
        }

        duty += step;

        k_msleep(PWM_UPDATE_MS);
    }
}

int app_pwm_init(void)
{
    if (!pwm_is_ready_dt(&pwm_led)) {
        printk("PWM device is not ready\n");
        return -ENODEV;
    }

    printk("PWM device: %s\n", pwm_led.dev->name);
    printk("PWM channel: %u\n", pwm_led.channel);
    printk("PWM period: %u ns\n", pwm_led.period);

    k_thread_create(&pwm_thread,
                    pwm_stack,
                    K_THREAD_STACK_SIZEOF(pwm_stack),
                    pwm_thread_handler,
                    NULL, NULL, NULL,
                    PWM_THREAD_PRIO,
                    0,
                    K_NO_WAIT);

    return 0;
}