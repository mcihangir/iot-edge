
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

#define LED2_NODE DT_ALIAS(led2)

static const struct gpio_dt_spec led2 =
    GPIO_DT_SPEC_GET(LED2_NODE, gpios);

/* Function prototype */
void led_thread(void *p1, void *p2, void *p3);

/* Semaphore definition */
K_SEM_DEFINE(led_sem, 0, 1);

/* Thread definition */
K_THREAD_DEFINE(led_thread_id,
                1024,
                led_thread,
                NULL, NULL, NULL,
                4, 0, 0);

/* Thread entry function */
void led_thread(void *p1, void *p2, void *p3)
{
    if (!gpio_is_ready_dt(&led2)) {
        return;
    }

    if (gpio_pin_configure_dt(&led2,
                              GPIO_OUTPUT_INACTIVE) < 0) {
        return;
    }

    while (1) {
        k_sem_take(&led_sem, K_FOREVER);

        gpio_pin_toggle_dt(&led2);
    }
}
