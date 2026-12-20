/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dfu_manager.h
 * @brief Synchronous MCUboot controls for thread context.
 */

#ifndef IOT_EDGE_DFU_MANAGER_H
#define IOT_EDGE_DFU_MANAGER_H

#include <zephyr/dfu/mcuboot.h>

/** Header metadata only. A readable header does not establish authenticity. */
struct dfu_status {
    int swap_type;
    bool confirmed;
    struct mcuboot_img_header_v1 primary;
    int secondary_rc; /**< Only access secondary when this is zero. */
    struct mcuboot_img_header_v1 secondary;
};

/** @brief Read current boot state. Returns zero or a negative errno. */
int dfu_manager_get_status(struct dfu_status *status);

/** @brief Schedule a complete staged image for one trial. Does not reboot. */
int dfu_manager_request_test(void);

/** @brief Accept the running trial after local health checks. */
int dfu_manager_confirm(void);

/** @brief Reset without modifying trailers. Returns -EBUSY if in use. */
int dfu_manager_reboot(void);

#endif /* IOT_EDGE_DFU_MANAGER_H */
