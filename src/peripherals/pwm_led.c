/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file pwm_led.c
 * @brief PWM-based LED control implementation.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <errno.h>

#include "pwm_led.h"

LOG_MODULE_REGISTER(pwm_led, CONFIG_APP_LOG_LEVEL);

#define PWM_LED_NODE       DT_ALIAS(pwm_led0)

#define PWM_THREAD_STACK   1024
#define PWM_THREAD_PRIO    5
#define PWM_UPDATE_MS      3

static const struct pwm_dt_spec pwm_led =
    PWM_DT_SPEC_GET(PWM_LED_NODE);

K_THREAD_STACK_DEFINE(pwm_stack, PWM_THREAD_STACK);

static struct k_thread pwm_thread;

/**
 * @brief PWM LED thread entry function.
 *
 * @details Periodically updates the PWM duty cycle
 *          to gradually increase and decrease LED brightness.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void pwm_thread_handler(void *p1,
                               void *p2,
                               void *p3)
{
    int duty = 0;
    int step = 1;
    int ret;
    uint32_t pulse;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("PWM LED thread started");

    while (1) {
        pulse = (uint64_t)pwm_led.period * duty / 100;

        ret = pwm_set_pulse_dt(&pwm_led, pulse);

        if (ret < 0) {
            LOG_ERR("Failed to set PWM pulse: %d", ret);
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

/**
 * @brief Initialize the PWM LED module.
 *
 * @details Validates the PWM device and creates
 *          the PWM LED control thread.
 *
 * @return 0 on success.
 * @return -ENODEV if the PWM device is not ready.
 */
int pwm_led_init(void)
{
    if (!pwm_is_ready_dt(&pwm_led)) {
        LOG_ERR("PWM device is not ready");
        return -ENODEV;
    }

    LOG_DBG("PWM device: %s", pwm_led.dev->name);
    LOG_DBG("PWM channel: %u", pwm_led.channel);
    LOG_DBG("PWM period: %u ns", pwm_led.period);

    k_thread_create(&pwm_thread,
                    pwm_stack,
                    K_THREAD_STACK_SIZEOF(pwm_stack),
                    pwm_thread_handler,
                    NULL, NULL, NULL,
                    PWM_THREAD_PRIO,
                    0,
                    K_NO_WAIT);

    LOG_INF("PWM LED initialized");

    return 0;
}