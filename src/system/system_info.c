/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file system_info.c
 * @brief Read-only system information provider.
 * @author Mehmet Cihangir
 * @date 2026-11-30
 */

#include <zephyr/kernel.h>
#include <zephyr/version.h>
#include <zephyr/app_version.h>

#include "system_info.h"

static const struct system_info info = {
    .device_name = "IoT Edge",
    .board = CONFIG_BOARD,
    .mcu = CONFIG_SOC,
    .architecture = "ARM Cortex-M33",
    .os = "Zephyr RTOS",
    .os_version = KERNEL_VERSION_STRING,
    .app_version = APP_VERSION_STRING,
    .flash_kb = CONFIG_FLASH_SIZE,
    .ram_kb = CONFIG_SRAM_SIZE,
};

/**
 * @brief Get read-only system information.
 *
 * @return Pointer to the system information structure.
 */
const struct system_info *system_info_get(void)
{
    return &info;
}