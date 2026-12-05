/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file app_zbus.c
 * @brief Application Zbus channel definitions.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include "app_zbus.h"

/* Outbound application data channel */
ZBUS_CHAN_DEFINE(
    outbound_data_chan,
    struct outbound_data_msg,
    NULL,
    NULL,
    ZBUS_OBSERVERS_EMPTY,
    ZBUS_MSG_INIT(0)
);