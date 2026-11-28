/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gpio_led.c
 * @brief GPIO-based LED control implementation.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(gpio_led, CONFIG_APP_LOG_LEVEL);

#define LED2_NODE              DT_ALIAS(led2)

#define LED_THREAD_STACK       1024
#define LED_THREAD_PRIORITY    4

/* GPIO definition */
static const struct gpio_dt_spec led2 =
    GPIO_DT_SPEC_GET(LED2_NODE, gpios);

/* Function prototype */
static void led_thread(void *p1,
                       void *p2,
                       void *p3);

/* Semaphore definition */
K_SEM_DEFINE(led_sem, 0, 1);

/* Thread definition */
K_THREAD_DEFINE(led_thread_id,
                LED_THREAD_STACK,
                led_thread,
                NULL, NULL, NULL,
                LED_THREAD_PRIORITY,
                0,
                0);

/**
 * @brief GPIO LED thread entry function.
 *
 * @details Initializes the GPIO LED and waits for
 *          semaphore events to toggle its state.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void led_thread(void *p1,
                       void *p2,
                       void *p3)
{
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    /* Check GPIO device */
    if (!gpio_is_ready_dt(&led2)) {
        LOG_ERR("LED GPIO device is not ready");
        return;
    }

    /* Configure LED as output */
    ret = gpio_pin_configure_dt(&led2,
                                GPIO_OUTPUT_INACTIVE);

    if (ret < 0) {
        LOG_ERR("LED configuration failed: %d", ret);
        return;
    }

    LOG_DBG("LED GPIO device: %s", led2.port->name);
    LOG_DBG("LED GPIO pin: %u", led2.pin);

    LOG_INF("GPIO LED initialized");

    while (1) {
        if (k_sem_take(&led_sem, K_FOREVER) == 0) {

            ret = gpio_pin_toggle_dt(&led2);

            if (ret < 0) {
                LOG_ERR("LED toggle failed: %d", ret);
            }
        }
    }

}