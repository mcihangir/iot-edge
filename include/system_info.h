/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file system_info.h
 * @brief Read-only system information interface.
 * @author Mehmet Cihangir
 * @date 2026-11-30
 */

#ifndef SYSTEM_INFO_H
#define SYSTEM_INFO_H

#include <stdint.h>

struct system_info {
    const char *device_name;
    const char *board;
    const char *mcu;
    const char *architecture;
    const char *os;
    const char *os_version;
    const char *app_version;
    uint32_t flash_kb;
    uint32_t ram_kb;
};

/**
 * @brief Get read-only system information.
 *
 * @return Pointer to the system information structure.
 */
const struct system_info *system_info_get(void);

#endif /* SYSTEM_INFO_H */