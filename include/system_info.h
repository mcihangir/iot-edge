/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file system_info.h
 * @brief Read-only system information interface.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#ifndef SYSTEM_INFO_H
#define SYSTEM_INFO_H

#include "data_types.h"

/**
 * @brief Get read-only system information.
 *
 * @return Pointer to the system information structure.
 */
const struct system_info *system_info_get(void);

#endif /* SYSTEM_INFO_H */
