/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gpio_button.c
 * @brief GPIO button handling and LED control implementation.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(gpio_button, CONFIG_APP_LOG_LEVEL);

#define BUTTON_NODE        DT_ALIAS(app_button)
#define BUTTON_LED_NODE    DT_ALIAS(button_led)

#define BUTTON_THREAD_STACK    1024
#define BUTTON_THREAD_PRIORITY 4

/* GPIO definitions */
static const struct gpio_dt_spec button =
    GPIO_DT_SPEC_GET(BUTTON_NODE, gpios);

static const struct gpio_dt_spec button_led =
    GPIO_DT_SPEC_GET(BUTTON_LED_NODE, gpios);

/* GPIO callback object */
static struct gpio_callback button_cb;

/* Function prototypes */
static void button_isr(const struct device *dev,
                       struct gpio_callback *cb,
                       uint32_t pins);

static void button_led_thread(void *p1,
                              void *p2,
                              void *p3);

/* Semaphore definition */
K_SEM_DEFINE(button_sem, 0, 1);

/* Thread definition */
K_THREAD_DEFINE(button_thread_id,
                BUTTON_THREAD_STACK,
                button_led_thread,
                NULL, NULL, NULL,
                BUTTON_THREAD_PRIORITY,
                0,
                0);

/**
 * @brief GPIO button interrupt callback.
 *
 * @details Signals the button thread through a semaphore.
 *
 * @param dev GPIO device.
 * @param cb GPIO callback object.
 * @param pins Interrupt pin mask.
 */
static void button_isr(const struct device *dev,
                       struct gpio_callback *cb,
                       uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);

    k_sem_give(&button_sem);
}

/**
 * @brief GPIO button thread entry function.
 *
 * @details Initializes GPIO devices and waits for button
 *          events to toggle the associated LED.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void button_led_thread(void *p1,
                              void *p2,
                              void *p3)
{
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    /* Check GPIO devices */
    if (!gpio_is_ready_dt(&button) ||
        !gpio_is_ready_dt(&button_led)) {
        LOG_ERR("GPIO devices are not ready");
        return;
    }

    /* Configure LED as output */
    ret = gpio_pin_configure_dt(&button_led,
                                GPIO_OUTPUT_INACTIVE);

    if (ret < 0) {
        LOG_ERR("LED configuration failed: %d", ret);
        return;
    }

    /* Configure button as input */
    ret = gpio_pin_configure_dt(&button, GPIO_INPUT);

    if (ret < 0) {
        LOG_ERR("Button configuration failed: %d", ret);
        return;
    }

    /* Initialize GPIO callback */
    gpio_init_callback(&button_cb,
                       button_isr,
                       BIT(button.pin));

    /* Register GPIO callback */
    ret = gpio_add_callback(button.port, &button_cb);

    if (ret < 0) {
        LOG_ERR("GPIO callback registration failed: %d", ret);
        return;
    }

    /* Enable GPIO interrupt */
    ret = gpio_pin_interrupt_configure_dt(
        &button,
        GPIO_INT_EDGE_TO_ACTIVE);

    if (ret < 0) {
        LOG_ERR("GPIO interrupt configuration failed: %d", ret);
        return;
    }

    LOG_DBG("Button GPIO device: %s", button.port->name);
    LOG_DBG("Button GPIO pin: %u", button.pin);

    LOG_DBG("LED GPIO device: %s", button_led.port->name);
    LOG_DBG("LED GPIO pin: %u", button_led.pin);

    LOG_INF("GPIO button initialized");

    while (1) {

        if (k_sem_take(&button_sem, K_FOREVER) == 0) {

            LOG_DBG("Button event received");

            ret = gpio_pin_toggle_dt(&button_led);

            if (ret < 0) {
                LOG_ERR("LED toggle failed: %d", ret);
            } else {
                LOG_DBG("LED toggled");
            }
        }
    }
}