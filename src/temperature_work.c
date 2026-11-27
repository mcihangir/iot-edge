
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/sys/printk.h>

/* Devicetree temperature sensor node */
//#define TEMP_NODE DT_NODELABEL(digi_die_temp)
#define TEMP_NODE DT_ALIAS(app_temp)

/* Zephyr device object */
static const struct device *temp_dev =
    DEVICE_DT_GET(TEMP_NODE);

/* Work handler prototype */
static void temp_work_handler(struct k_work *work);

/* Define delayed work */
K_WORK_DELAYABLE_DEFINE(temp_work, temp_work_handler);

/* Workqueue handler */
static void temp_work_handler(struct k_work *work)
{
    struct sensor_value temp;
    int ret;

    ARG_UNUSED(work);

    /* Fetch temperature measurement */
    ret = sensor_sample_fetch(temp_dev);

    if (ret == 0) {
        /* Read temperature channel */
        ret = sensor_channel_get(
            temp_dev,
            SENSOR_CHAN_DIE_TEMP,
            &temp
        );
    }

    if (ret == 0) {
        printk("[TEMP] MCU Temperature: %d.%06d C\n",
               temp.val1,
               temp.val2);
    } else {
        printk("[TEMP] Sensor read error: %d\n", ret);
    }

    /* Schedule next measurement */
    k_work_reschedule(&temp_work, K_SECONDS(20));
}

/* Initialize temperature monitor */
static int temperature_init(void)
{
    if (!device_is_ready(temp_dev)) {
        printk("[TEMP] Sensor not ready\n");
        return -ENODEV;
    }

    printk("[TEMP] Sensor initialized\n");

    /* First measurement after 5 seconds */
    k_work_schedule(&temp_work, K_SECONDS(5));

    return 0;
}

/* Run initialization after drivers */
SYS_INIT(temperature_init, APPLICATION, 90);
