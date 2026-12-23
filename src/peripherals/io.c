/**
 * SPDX-License-Identifier: Apache-2.0
 * @file io.c
 * @brief Logical GPIO mapping, input events and serialized output access.
 * @author Mehmet Cihangir
 */
#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include "io.h"

LOG_MODULE_REGISTER(io, CONFIG_APP_LOG_LEVEL);

struct output_channel {
    struct gpio_dt_spec pin;
    bool toggle_only;
    bool ready;
};

static struct output_channel outputs[] = {
    [IO_OUTPUT_1 - 1] = { .pin = GPIO_DT_SPEC_GET(DT_ALIAS(digital_out1), gpios) },
    [IO_OUTPUT_2 - 1] = { .pin = GPIO_DT_SPEC_GET(DT_ALIAS(digital_out2), gpios), .toggle_only = true },
};

static const struct gpio_dt_spec input = GPIO_DT_SPEC_GET(DT_ALIAS(digital_in1), gpios);
static struct gpio_callback input_callback;
static bool input_ready;
static K_SEM_DEFINE(input_event, 0, 1);
static K_MUTEX_DEFINE(output_lock);

/** @brief Signal the consumer without performing output operations in interrupt context. */
static void input_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    k_sem_give(&input_event);
}

/** @brief Keep polling available if interrupt registration fails. */
static int configure_input(void)
{
    if (!gpio_is_ready_dt(&input)) {
        return -ENODEV;
    }
    int rc = gpio_pin_configure_dt(&input, GPIO_INPUT);

    if (rc) {
        return rc;
    }
    input_ready = true;
    gpio_init_callback(&input_callback, input_isr, BIT(input.pin));
    rc = gpio_add_callback(input.port, &input_callback);
    if (rc) {
        return rc;
    }
    rc = gpio_pin_interrupt_configure_dt(&input, GPIO_INT_EDGE_TO_ACTIVE);
    if (rc) {
        gpio_remove_callback(input.port, &input_callback);
    }
    return rc;
}

int io_init(void)
{
    int first_error = 0;

    k_mutex_lock(&output_lock, K_FOREVER);
    for (size_t i = 0; i < ARRAY_SIZE(outputs); i++) {
        const struct gpio_dt_spec *pin = &outputs[i].pin;
        int rc = gpio_is_ready_dt(pin) ? gpio_pin_configure_dt(pin, GPIO_OUTPUT_INACTIVE) : -ENODEV;

        outputs[i].ready = rc == 0;
        if (rc) {
            LOG_ERR("Output %u init failed: %d", (unsigned)i + 1, rc);
            if (!first_error) {
                first_error = rc;
            }
        } else {
            LOG_INF("Output %u port=%s pin=%u", (unsigned)i + 1, pin->port->name, (unsigned)pin->pin);
        }
    }
    k_mutex_unlock(&output_lock);

    int rc = configure_input();

    if (rc) {
        LOG_ERR("Input 1 init failed: %d", rc);
    }
    return first_error ? first_error : rc;
}

int io_get(uint32_t *state)
{
    if (!state) {
        return -EINVAL;
    }
    if (!input_ready) {
        return -EAGAIN;
    }
    int value = gpio_pin_get_dt(&input);

    if (value < 0) {
        return value;
    }
    *state = value ? BIT(0) : 0;
    return 0;
}

int io_wait(k_timeout_t timeout)
{
    return k_sem_take(&input_event, timeout);
}

/** @brief Validate the channel before indexing. A toggle never uses a cached level. */
static int write_output(uint32_t channel, bool toggle, bool active)
{
    if (!channel || channel > ARRAY_SIZE(outputs)) {
        return -EINVAL;
    }
    const struct output_channel *out = &outputs[channel - 1];

    if (!toggle && out->toggle_only) {
        return -EINVAL;
    }
    k_mutex_lock(&output_lock, K_FOREVER);
    if (!out->ready) {
        k_mutex_unlock(&output_lock);
        return -EAGAIN;
    }
    int rc = toggle ? gpio_pin_toggle_dt(&out->pin) : gpio_pin_set_dt(&out->pin, active);

    if (!out->toggle_only) {
        int level = gpio_pin_get_dt(&out->pin);

        LOG_INF("channel=%u action=%s rc=%d readback=%d", (unsigned)channel,
                toggle ? "toggle" : (active ? "set" : "clear"), rc, level);
    }
    k_mutex_unlock(&output_lock);
    return rc;
}

int io_set(uint32_t channel, bool active)
{
    return write_output(channel, false, active);
}

int io_toggle(uint32_t channel)
{
    return write_output(channel, true, false);
}
