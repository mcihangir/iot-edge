/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gnss.c
 * @brief GNSS positioning simulation provider.
 * @author Mehmet Cihangir
 * @date 2026-11-30
 */

#include <stddef.h>
#include <errno.h>

#include "gnss.h"

static const struct gnss_data simulated_data = {
    .latitude_e6 = 40876000,
    .longitude_e6 = 29234000,
    .altitude_mm = 15000,
    .speed_mm_s = 0,
    .satellites = 0,
    .fix = false,
    .simulated = true,
};

/**
 * @brief Get current GNSS positioning information.
 *
 * @param[out] data Pointer to the destination GNSS data structure.
 *
 * @return 0 on success, -EINVAL if data is NULL.
 */
int gnss_get_data(struct gnss_data *data)
{
    if (data == NULL) {
        return -EINVAL;
    }

    *data = simulated_data;

    return 0;
}