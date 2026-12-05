/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file app_zbus.h
 * @brief Application Zbus message types and channel declarations.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef APP_ZBUS_H_
#define APP_ZBUS_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/zbus/zbus.h>

#define OUTBOUND_DATA_MAX_SIZE 256

/**
 * @brief Outbound application data message.
 */
struct outbound_data_msg {
    uint16_t len;
    char payload[OUTBOUND_DATA_MAX_SIZE];
};

/* Outbound data channels */
ZBUS_CHAN_DECLARE(outbound_data_chan);

#endif /* APP_ZBUS_H_ */