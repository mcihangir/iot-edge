
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

#define BUTTON_NODE DT_ALIAS(app_button)
#define BUTTON_LED_NODE DT_ALIAS(button_led)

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
                1024,
                button_led_thread,
                NULL, NULL, NULL,
                4, 0, 0);

/* GPIO interrupt callback */
static void button_isr(const struct device *dev,
                       struct gpio_callback *cb,
                       uint32_t pins)
{
    k_sem_give(&button_sem);
}

/* Thread function */
static void button_led_thread(void *p1,
                              void *p2,
                              void *p3)
{
    /* Check devices */
    if (!gpio_is_ready_dt(&button) ||
        !gpio_is_ready_dt(&button_led)) {
        return;
    }

    /* Configure LED as output */
    if (gpio_pin_configure_dt(&button_led,
                              GPIO_OUTPUT_INACTIVE) < 0) {
        return;
    }

    /* Configure button as input */
    if (gpio_pin_configure_dt(&button,
                              GPIO_INPUT) < 0) {
        return;
    }

    /* Initialize GPIO callback */
    gpio_init_callback(&button_cb,
                       button_isr,
                       BIT(button.pin));

    /* Register GPIO callback */
    if (gpio_add_callback(button.port,
                          &button_cb) < 0) {
        return;
    }

    /* Enable GPIO interrupt */
    if (gpio_pin_interrupt_configure_dt(
            &button,
            GPIO_INT_EDGE_TO_ACTIVE) < 0) {
        return;
    }

    while (1) {

        if (k_sem_take(&button_sem, K_FOREVER) == 0) {

            gpio_pin_toggle_dt(&button_led);
        }
    }
}
