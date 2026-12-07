/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gnss.c
 * @brief GNSS positioning simulation provider.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#include <stddef.h>
#include <errno.h>

#include "gnss.h"

/**
 * @brief Get current GNSS positioning information.
 *
 * The caller-owned message type field is left unchanged.
 *
 * @param[out] data Pointer to the destination GNSS data structure. Only positioning fields are written.
 *
 * @return 0 on success, -EINVAL if data is NULL.
 */
int gnss_get_data(struct gnss_data *data)
{
    if (data == NULL) {
        return -EINVAL;
    }

    data->latitude_e6 = 40876000;
    data->longitude_e6 = 29234000;
    data->altitude_mm = 15000;
    data->speed_mm_s = 0;
    data->satellites = 0;
    data->fix = false;
    data->simulated = true;

    return 0;
}
