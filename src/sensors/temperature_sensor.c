
/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file temperature_sensor.c
 * @brief Periodic MCU temperature monitoring implementation.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>
#include <zephyr/init.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <stdint.h>

#include "temperature_sensor.h"

//LOG_MODULE_REGISTER(temperature_sensor, CONFIG_APP_LOG_LEVEL);
LOG_MODULE_REGISTER(temperature_sensor, LOG_LEVEL_ERR);


#define TEMP_NODE              DT_ALIAS(app_temp)

#define TEMP_INITIAL_DELAY_SEC 5
#define TEMP_UPDATE_SEC        20

#define TEMP_NOT_AVAILABLE     INT32_MIN

/* Latest temperature measurement in millidegrees Celsius */
static atomic_t last_temperature_mc = ATOMIC_INIT(TEMP_NOT_AVAILABLE);

/* Temperature sensor device */
static const struct device *temp_dev =
    DEVICE_DT_GET(TEMP_NODE);

/* Work handler prototype */
static void temp_work_handler(struct k_work *work);

/* Delayable work definition */
K_WORK_DELAYABLE_DEFINE(temp_work, temp_work_handler);

/**
 * @brief Temperature sensor work handler.
 *
 * @details Periodically reads the MCU die temperature,
 *          stores the latest measurement and reschedules
 *          the next measurement.
 *
 * @param work Work item.
 */
static void temp_work_handler(struct k_work *work)
{
    struct sensor_value temp;
    int32_t temperature_mc;
    int ret;

    ARG_UNUSED(work);

    /* Fetch temperature measurement */
    ret = sensor_sample_fetch(temp_dev);

    if (ret == 0) {
        /* Read temperature channel */
        ret = sensor_channel_get(
            temp_dev,
            SENSOR_CHAN_DIE_TEMP,
            &temp);
    }

    if (ret == 0) {

        /* Convert temperature to millidegrees Celsius */
        temperature_mc = (temp.val1 * 1000) + (temp.val2 / 1000);

        /* Atomically store the latest measurement */
        atomic_set(&last_temperature_mc, temperature_mc);

        LOG_INF("MCU temperature: %d.%06d C",
                temp.val1,
                temp.val2);

    } else {
        LOG_ERR("Sensor read failed: %d", ret);
    }

    /* Schedule next measurement */
    k_work_reschedule(&temp_work,
                      K_SECONDS(TEMP_UPDATE_SEC));
}

/**
 * @brief Get the latest measured MCU die temperature.
 *
 * @param[out] temperature_mc Temperature in millidegrees Celsius.
 *
 * @return 0 on success.
 * @return -EAGAIN if no measurement is available.
 * @return -EINVAL if the output pointer is NULL.
 */
int temperature_sensor_get_mc(int32_t *temperature_mc)
{
    atomic_val_t value;

    if (temperature_mc == NULL) {
        return -EINVAL;
    }

    value = atomic_get(&last_temperature_mc);

    if (value == TEMP_NOT_AVAILABLE) {
        return -EAGAIN;
    }

    *temperature_mc = (int32_t)value;

    return 0;
}

/**
 * @brief Initialize the temperature sensor module.
 *
 * @details Validates the sensor device and schedules
 *          the first temperature measurement.
 *
 * @return 0 on success.
 * @return -ENODEV if the sensor device is not ready.
 */
static int temperature_init(void)
{
    if (!device_is_ready(temp_dev)) {
        LOG_ERR("Temperature sensor is not ready");
        return -ENODEV;
    }

    LOG_DBG("Sensor device: %s", temp_dev->name);
    LOG_DBG("Measurement interval: %d seconds",
            TEMP_UPDATE_SEC);

    LOG_INF("Temperature sensor initialized");

    /* Schedule first measurement */
    k_work_schedule(&temp_work,
                    K_SECONDS(TEMP_INITIAL_DELAY_SEC));

    return 0;
}

/* Run initialization after drivers */
SYS_INIT(temperature_init, APPLICATION, 90);
