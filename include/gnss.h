/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gnss.h
 * @brief GNSS positioning information interface.
 * @author Mehmet Cihangir
 * @date 2026-11-30
 */

#ifndef GNSS_H
#define GNSS_H

#include <stdint.h>
#include <stdbool.h>

struct gnss_data {
    int32_t latitude_e6;
    int32_t longitude_e6;
    int32_t altitude_mm;
    uint32_t speed_mm_s;
    uint8_t satellites;
    bool fix;
    bool simulated;
};

/**
 * @brief Get current GNSS positioning information.
 *
 * @param[out] data Pointer to the destination GNSS data structure.
 *
 * @return 0 on success, negative error code on failure.
 */
int gnss_get_data(struct gnss_data *data);

#endif /* GNSS_H */