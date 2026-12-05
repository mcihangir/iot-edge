
/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file temperature_sensor.h
 * @brief Public API for MCU temperature monitoring.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#ifndef TEMPERATURE_SENSOR_H
#define TEMPERATURE_SENSOR_H

#include <stdint.h>

/**
 * @brief Get the latest measured MCU die temperature.
 *
 * @param[out] temperature_mc Temperature in millidegrees Celsius.
 *
 * @return 0 on success.
 * @return -EAGAIN if no measurement is available.
 * @return -EINVAL if the output pointer is NULL.
 */
int temperature_sensor_get_mc(int32_t *temperature_mc);

#endif /* TEMPERATURE_SENSOR_H */
