/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file gnss.h
 * @brief GNSS positioning information interface.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#ifndef GNSS_H
#define GNSS_H

#include "data_types.h"

/**
 * @brief Get current GNSS positioning information.
 *
 * The caller-owned message type field is left unchanged.
 *
 * @param[out] data Pointer to the destination GNSS data structure. Only positioning fields are written.
 *
 * @return 0 on success, negative error code on failure.
 */
int gnss_get_data(struct gnss_data *data);

#endif /* GNSS_H */
