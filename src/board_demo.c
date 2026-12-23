/**
 * SPDX-License-Identifier: Apache-2.0
 * @file board_demo.c
 * @brief Input-to-output toggle, periodic output and optional PWM ramp.
 * @author Mehmet Cihangir
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "board_demo.h"
#include "io.h"
#ifdef CONFIG_BOARD_PWM_RAMP
#include "pwm.h"
#endif

LOG_MODULE_REGISTER(board_demo, CONFIG_APP_LOG_LEVEL);

#define TOGGLE_INTERVAL_MS 1000
#define RAMP_STEP_MS 3

/** @brief Wake on input or the next periodic deadline. Skip missed intervals. */
static void digital_demo(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    int64_t next = k_uptime_get();

    while (true) {
        int64_t now = k_uptime_get();

        if (now >= next) {
            int rc = io_toggle(IO_OUTPUT_2);

            if (rc) {
                LOG_DBG("Periodic toggle failed: %d", rc);
            }
            next += ((now - next) / TOGGLE_INTERVAL_MS + 1) * TOGGLE_INTERVAL_MS;
        }
        int64_t remaining = next - k_uptime_get();

        if (remaining > 0 && io_wait(K_MSEC(remaining)) == 0) {
            int rc = io_toggle(IO_OUTPUT_1);

            if (rc) {
                LOG_WRN("Input toggle failed: %d", rc);
            }
        }
    }
}

K_THREAD_DEFINE(digital_demo_tid, 1024, digital_demo, NULL, NULL, NULL, 4, 0, SYS_FOREVER_MS);

#ifdef CONFIG_BOARD_PWM_RAMP
/** @brief Sweep the first PWM output in one-percent steps. */
static void pwm_ramp(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    int duty = 0;
    int step = 1;

    while (true) {
        int rc = pwm_set_duty(1, (uint32_t)duty);

        if (rc) {
            LOG_ERR("PWM ramp stopped: %d", rc);
            return;
        }
        if (duty == 100) {
            step = -1;
        } else if (duty == 0) {
            step = 1;
        }
        duty += step;
        k_msleep(RAMP_STEP_MS);
    }
}

K_THREAD_DEFINE(pwm_ramp_tid, 1024, pwm_ramp, NULL, NULL, NULL, 5, 0, SYS_FOREVER_MS);
#endif

void board_demo_start(void)
{
    k_thread_start(digital_demo_tid);
#ifdef CONFIG_BOARD_PWM_RAMP
    k_thread_start(pwm_ramp_tid);
#endif
}
