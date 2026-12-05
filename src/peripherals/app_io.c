/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file app_io.c
 * @brief Application digital I/O management.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>

#include "app_io.h"

LOG_MODULE_REGISTER(app_io, CONFIG_APP_LOG_LEVEL);

#define BUTTON_NODE DT_ALIAS(app_button)

/* GPIO definitions */
static const struct gpio_dt_spec button =
    GPIO_DT_SPEC_GET(BUTTON_NODE, gpios);

/* Initialization state */
static atomic_t io_ready = ATOMIC_INIT(0);

/**
 * @brief Initialize application digital I/O.
 *
 * @return 0 on success, negative errno on failure.
 */
int app_io_init(void)
{
    int ret;

    if (!gpio_is_ready_dt(&button)) {
        LOG_ERR("GPIO device is not ready");
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&button, GPIO_INPUT);

    if (ret < 0) {
        LOG_ERR("GPIO configuration failed: %d", ret);
        return ret;
    }

    atomic_set(&io_ready, 1);

    LOG_INF("Application I/O initialized");

    return 0;
}

/**
 * @brief Get current digital I/O states.
 *
 * @param state Pointer to the 32-bit I/O bitmap.
 *
 * @return 0 on success, negative errno on failure.
 */
int app_io_get(uint32_t *state)
{
    uint32_t io = 0;
    int ret;

    if (state == NULL) {
        return -EINVAL;
    }

    if (!atomic_get(&io_ready)) {
        return -EAGAIN;
    }

    /* Read button state */
    ret = gpio_pin_get_dt(&button);

    if (ret < 0) {
        return ret;
    }

    if (ret > 0) {
        io |= APP_IO_BUTTON;
    }

    *state = io;

    return 0;
}